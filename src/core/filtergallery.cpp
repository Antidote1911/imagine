// Galerie de filtres : réglages et calculs de PhotoCraft (crates/algo/src/artistic.rs, artistic_fx.rs, cutout/).
#include "filtergallery.h"

#include "base64.h"
#include "cutout.h"
#include "parallel.h"
#include "unwritten.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <type_traits>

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
    case ParamKind::Range: return !std::isfinite(v) ? p->def : scale < 1 ? v : std::clamp(v, p->min, p->max);
    case ParamKind::Choice: return std::isfinite(v) ? std::clamp(std::round(v), 0.0f, static_cast<float>(p->choices.size()) - 1) : 0;
    case ParamKind::Bool: return std::isfinite(v) && v != 0 ? 1.0f : 0.0f;
    }
    return v;
}

void Effect::set(const std::string& key, float v)
{
    if (paramOf(filter, key)) {
        if (key == "texture") texture_.reset();
        values[key] = v;
        values[key] = get(key);
    }
}

std::string Effect::choice(const std::string& key) const
{
    if (key == "texture" && texture_) return "custom";
    const Param* p = paramOf(filter, key);
    if (!p || p->kind != ParamKind::Choice || p->choices.empty()) return {};
    return p->choices[static_cast<size_t>(get(key))];
}

std::string Texture::encode() const
{
    return std::to_string(w) + ',' + std::to_string(h) + ',' + base64Encode(pixels);
}

bool Effect::setTexture(int w, int h, std::vector<uint8_t> pixels)
{
    const Param* p = paramOf(filter, "texture");
    if (!p || p->kind != ParamKind::Choice || w < 1 || h < 1 || w > Texture::maxSide || h > Texture::maxSide ||
        pixels.size() != static_cast<size_t>(w * h)) return false;
    texture_ = std::make_shared<const Texture>(Texture{w, h, std::move(pixels)});
    return true;
}

bool Effect::setTexture(std::string_view data)
{
    const auto dimension = [&](int& v) {
        const char* end = data.data() + data.size();
        const auto [next, ec] = std::from_chars(data.data(), end, v);
        if (ec != std::errc{} || next == end || *next != ',' || v < 1 || v > Texture::maxSide) return false;
        data.remove_prefix(static_cast<size_t>(next - data.data()) + 1);
        return true;
    };
    int w, h;
    if (data.empty() || !dimension(w) || !dimension(h) || data.size() != static_cast<size_t>((w * h + 2) / 3 * 4)) return false;
    auto pixels = base64Decode(data);
    return pixels && setTexture(w, h, std::move(*pixels));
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

// Grands plans, écrits en entier avant d'être lus
using Plane = Unzeroed<float>;
using Pixels = Unzeroed<Px>;

// La fenêtre de travail : couleur sRGB de chaque pixel, coin (x0, y0) dans le document
struct Win {
    int x0 = 0, y0 = 0, w = 0, h = 0;
    Pixels c;
    std::pair<int, int> xy(size_t i) const { return {x0 + static_cast<int>(i % static_cast<size_t>(w)), y0 + static_cast<int>(i / static_cast<size_t>(w))}; }
    std::vector<float> tone() const; // moyenne des trois couleurs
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
inline float remEuclid(float a, float b)
{
    const float r = std::fmod(a, b);
    return r < 0 ? r + b : r;
}
// Conversion à la façon de Rust (troncature, saturée, NaN → 0)
inline int toInt(float v) { return std::isnan(v) ? 0 : static_cast<int>(std::clamp(v, -2.0e9f, 2.0e9f)); }
inline size_t toSize(float v) { return std::isnan(v) || v <= 0 ? 0 : static_cast<size_t>(std::min(v, 1.0e9f)); }

// Les filtres Esquisse lisent le ton d'une couleur dans la moyenne de ses couches, pas dans sa luminance (PhotoCraft #28778)
std::vector<float> Win::tone() const
{
    std::vector<float> out(c.size());
    for (size_t i = 0; i < c.size(); ++i) out[i] = (c[i][0] + c[i][1] + c[i][2]) / 3;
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
            cancellationPoint();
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

void lineBlur3(Pixels& c, int w, int h, std::pair<int, int> d, size_t r) { lineBlur(c.data()->data(), 3, w, h, d, r); }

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

// Mise à l’échelle bilinéaire d’une surface périodique. Les pixels à
// cheval sur le raccord prennent leur voisin dans la tuile suivante.
std::vector<float> scaleSurface(const std::vector<float>& original, int width, int height, int w, int h)
{
    const auto at = [&](int x, int y) { return original[((y + height) % height) * width + (x + width) % width]; };
    std::vector<float> scaled(static_cast<size_t>(w * h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float fx = (static_cast<float>(x) + 0.5f) * static_cast<float>(width) / static_cast<float>(w) - 0.5f;
            const float fy = (static_cast<float>(y) + 0.5f) * static_cast<float>(height) / static_cast<float>(h) - 0.5f;
            const int ix = toInt(std::floor(fx)), iy = toInt(std::floor(fy));
            const float dx = fx - static_cast<float>(ix), dy = fy - static_cast<float>(iy);
            const float a = std::lerp(at(ix, iy), at(ix + 1, iy), dx);
            const float b = std::lerp(at(ix, iy + 1), at(ix + 1, iy + 1), dx);
            scaled[y * w + x] = std::lerp(a, b, dy);
        }
    return scaled;
}

// Une texture importée se redimensionne d'abord en largeur, puis en
// hauteur. Chaque passe arrondit le gris avant la suivante. En réduction,
// pondérer les pixels par la fraction de leur surface qui reste visible.
template<class Read> int textureSample(int i, int src, int dst, Read read)
{
    if (src == dst) return read(i);
    if (dst < src) {
        const int begin = i * src, end = begin + src;
        int sum = 0;
        for (int j = begin / dst; j * dst < end; ++j) {
            const int overlap = std::min(end, (j + 1) * dst) - std::max(begin, j * dst);
            sum += read(j) * overlap;
        }
        return (sum + src / 2) / src;
    }
    // En agrandissement, les extrémités coïncident. Les deux poids
    // sont flottants, leur application aux gris se fait en double.
    const int pos = i * (src - 1), left = pos / (dst - 1);
    const float t = static_cast<float>(pos % (dst - 1)) / (dst - 1);
    return static_cast<int>(std::round(double(1.f - t) * read(left) + double(t) * read(std::min(left + 1, src - 1))));
}

std::vector<float> scaledTexture(const Texture& texture, int w, int h, float depth)
{
    std::vector<uint8_t> rows(static_cast<size_t>(w) * texture.h);
    for (int y = 0; y < texture.h; ++y) {
        const auto read = [&](int x) { return texture.pixels[y * texture.w + x]; };
        for (int x = 0; x < w; ++x) rows[y * w + x] = static_cast<uint8_t>(textureSample(x, texture.w, w, read));
    }
    std::vector<float> result(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto read = [&](int j) { return rows[j * w + x]; };
            result[y * w + x] = textureSample(y, texture.h, h, read) * (depth / 255);
        }
    return result;
}

// Une texture importée garde ses proportions et son contraste. Les gris
// décrivent des hauteurs, avant éclairage ou déformation de la surface.
struct Surface {
    int width, height, w, h;

    Surface(const Effect& e, int cols, int rows)
    {
        width = e.texture() ? e.texture()->w : cols;
        height = e.texture() ? e.texture()->h : rows;
        const float scale = e.get("scaling") / 100;
        w = std::max(1, toInt(std::round(static_cast<float>(width) * scale)));
        h = std::max(1, toInt(std::round(static_cast<float>(height) * scale)));
    }

    template<class Fn> std::vector<float> make(const Effect& e, float depth, Fn preset) const
    {
        if (const auto* texture = e.texture()) return scaledTexture(*texture, w, h, depth);
        auto original = preset();
        if (w == width && h == height) return original;
        return scaleSurface(original, width, height, w, h);
    }

    int index(int x, int y) const
    {
        const auto wrap = [](int v, int n) { return (v % n + n) % n; };
        return wrap(y, h) * w + wrap(x, w);
    }
};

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

// Éclaircit les hautes lumières (« Zone de lumière » et « Intensité » d'Étalement). before : la couche la plus claire avant
// l'assombrissement. La zone, de 0 à 20, descend le début de 201 à 0 et le ton rendu blanc de 255 à 145, l'intensité est la part
// ajoutée, et les couches gardent leurs proportions (PhotoCraft #28520)
Px highlights(const Px& p, float before, float area, float intensity)
{
    const float start = 0.787f * (1 - area / 20), full = 1 - 0.432f * area / 20;
    const float lift = std::clamp((before - start) / (full - start), 0.0f, 1.0f) * intensity / 10;
    const float own = std::ranges::max(p), to = std::max(own, std::clamp(own + lift, 0.0f, 1.0f)); // plus clair que le blanc : tel quel
    if (own <= 0) return {to, to, to};
    return map(p, [own, to](float v) { return v / own * to; });
}

// Une passe sur un plan de gris, bords prolongés. Les deux directions parcourent
// les pixels contigus d'une ligne dans la boucle interne.
template <class In, class Out> void smoothPlane(const In& src, Out& dst, int w, int h, const std::vector<float>& kernel, bool vertical)
{
    const int origin = static_cast<int>(kernel.size() / 2);
    const size_t width = static_cast<size_t>(w);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        float* out = dst.data() + y * width;
        std::fill_n(out, w, 0.0f);
        for (size_t tap = 0; tap < kernel.size(); ++tap) {
            const int i = static_cast<int>(tap) - origin;
            const float weight = kernel[tap];
            const size_t row = vertical ? static_cast<size_t>(std::clamp(static_cast<int>(y) + i, 0, h - 1)) : y;
            const float* in = src.data() + row * width;
            const int dx = vertical ? 0 : i;
            const int left = std::clamp(-dx, 0, w), right = std::clamp(w - dx, 0, w);
            for (int x = 0; x < left; ++x) out[x] += weight * in[0];
            for (int x = left; x < right; ++x) out[x] += weight * in[x + dx];
            for (int x = right; x < w; ++x) out[x] += weight * in[w - 1];
        }
    });
}

float fiberLength(const Effect& e) { return std::clamp(e.get("fiberLength"), e.scale < 1 ? 1.0f : 3.0f, 50.0f); }

inline int strokeByte(float v) { return toInt(clamp01(v) * 255 + 0.5f); }

// Les trois primaires pures donnent 85 sur les mires de la galerie. L'arrondi
// supérieur de la moyenne est visible dans les pentes de Bas-relief.
inline int sketchTone(const Px& p) { return (strokeByte(p[0]) + strokeByte(p[1]) + strokeByte(p[2]) + 2) / 3; }

Plane sketchGrey(const Win& win, int margin = 0, SampleType sample = SampleType::U8)
{
    const int w = win.w + 2 * margin, h = win.h + 2 * margin;
    Plane out(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const auto* row = win.c.data() + static_cast<size_t>(std::clamp(static_cast<int>(y) - margin, 0, win.h - 1)) * win.w;
        for (int x = 0; x < w; ++x) {
            const auto& p = row[std::clamp(x - margin, 0, win.w - 1)];
            const float v = sample == SampleType::U8 ? static_cast<float>(sketchTone(p)) : 85 * (p[0] + p[1] + p[2]);
            out[y * w + x] = std::isfinite(v) ? v : 0.f;
        }
    });
    return out;
}

// Les sommes des carrés de side pixels des lignes first à last - 1, bords prolongés : put(y, sums). row(y) rend la ligne y, de
// valeurs entières. Une ligne et une colonne entrent à chaque pas, une autre sort. Avec un côté pair, le pixel central
// appartient à la moitié droite et basse du carré
template <class Row, class Put> void slideSums(int w, int h, int side, int first, int last, Row row, Put put)
{
    const int before = side / 2, after = side - 1 - before;
    std::vector<int> cols(static_cast<size_t>(w)), sums(cols.size());
    const auto line = [&](int y) { return row(std::clamp(y, 0, h - 1)); };
    for (int i = -before; i <= after; ++i) {
        const auto* in = line(first + i);
        for (int x = 0; x < w; ++x) cols[static_cast<size_t>(x)] += static_cast<int>(in[x]);
    }
    for (int y = first; y < last; ++y) {
        if (y > first) {
            const auto *in = line(y + after), *out = line(y - 1 - before);
            int* const to = cols.data();
            for (int x = 0; x < w; ++x) to[x] += static_cast<int>(in[x]) - static_cast<int>(out[x]);
        }
        const auto col = [&](int x) { return cols[static_cast<size_t>(std::clamp(x, 0, w - 1))]; };
        int sum = 0;
        for (int i = -before; i <= after; ++i) sum += col(i);
        sums[0] = sum;
        const int from = std::min(before + 1, w), to = std::max(from, w - after);
        for (int x = 1; x < from; ++x) sums[static_cast<size_t>(x)] = sum += col(x + after) - col(x - 1 - before);
        for (int x = from; x < to; ++x) sums[static_cast<size_t>(x)] = sum += cols[static_cast<size_t>(x + after)] - cols[static_cast<size_t>(x - 1 - before)];
        for (int x = to; x < w; ++x) sums[static_cast<size_t>(x)] = sum += col(x + after) - col(x - 1 - before);
        put(y, sums.data());
    }
}

// Un ou deux lissages d'un plan de valeurs entières, sur place : par bandes, qui gardent à part les lignes de leurs voisines.
// Rend false, sans rien changer, si une valeur n'est pas entière ou si une somme dépasserait les entiers exacts d'un float
bool averageWhole(float* values, int w, int h, int side, int passes, float shift)
{
    constexpr int kRows = 32;
    const int before = side / 2, after = side - 1 - before;
    const int above = passes * before, rows = passes * (side - 1);
    const auto width = static_cast<size_t>(w), bands = static_cast<size_t>((h + kRows - 1) / kRows);
    const float area = static_cast<float>(side * side), limit = std::floor(16777216.f / area);
    Plane edges(bands * static_cast<size_t>(rows) * width);
    std::atomic<bool> whole{true};
    parallelFor(bands, [&](size_t k) {
        const int start = static_cast<int>(k) * kRows, end = std::min(start + kRows, h);
        for (int y = start; whole && y < end; ++y) {
            const float* row = values + static_cast<size_t>(y) * width;
            int same = 1;
            for (int x = 0; x < w; ++x) same &= static_cast<float>(static_cast<int>(std::min(std::max(-limit, row[x]), limit))) == row[x];
            if (!same) whole = false;
        }
        for (int j = 0; j < rows; ++j)
            if (const int y = j < above ? start - above + j : end + j - above; y >= 0 && y < h)
                std::copy_n(values + static_cast<size_t>(y) * width, w, edges.data() + (k * static_cast<size_t>(rows) + static_cast<size_t>(j)) * width);
    });
    if (!whole) return false;
    parallelFor(bands, [&](size_t k) {
        const int start = static_cast<int>(k) * kRows, end = std::min(start + kRows, h);
        const auto source = [&](int y) -> const float* {
            if (y >= start && y < end) return values + static_cast<size_t>(y) * width;
            const int j = y < start ? y - start + above : y - end + above;
            return edges.data() + (k * static_cast<size_t>(rows) + static_cast<size_t>(j)) * width;
        };
        const auto level = [&](const int* sums, float* out) { // la partie entière de la moyenne
            for (int x = 0; x < w; ++x) {
                const float v = static_cast<float>(sums[x]) / area - shift, t = static_cast<float>(static_cast<int>(v));
                out[x] = t - static_cast<float>(t > v);
            }
        };
        const int first = passes > 1 ? std::max(start - before, 0) : start, last = passes > 1 ? std::min(end + after, h) : end;
        Plane once(static_cast<size_t>(last - first) * width);
        const auto row = [&](int y) { return once.data() + static_cast<size_t>(y - first) * width; };
        slideSums(w, h, side, first, last, source, [&](int y, const int* sums) { level(sums, row(y)); });
        if (passes > 1) slideSums(w, h, side, start, end, row, [&](int y, const int* sums) { level(sums, values + static_cast<size_t>(y) * width); });
        else std::copy_n(once.data(), once.size(), values + static_cast<size_t>(start) * width);
    });
    return true;
}

// Sommes entières, division après les deux axes. Avec un côté pair, le
// pixel central appartient à la moitié droite et basse de la fenêtre.
template <class Values> void squareAverage(Values& values, int w, int h, int side, int passes, SampleType sample = SampleType::U8, float shift = 0)
{
    if (side <= 1 || w <= 0 || h <= 0) return;
    if (sample == SampleType::U8 && passes <= 2 && averageWhole(values.data(), w, h, side, passes, shift)) return;
    std::vector<float> kernel(static_cast<size_t>(side), 1);
    Plane tmp(values.size());
    const float area = static_cast<float>(side * side);
    for (int pass = 0; pass < passes; ++pass) {
        smoothPlane(values, tmp, w, h, kernel, false);
        smoothPlane(tmp, values, w, h, kernel, true);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            float* const row = values.data() + y * static_cast<size_t>(w);
            if (sample == SampleType::U8)
                for (int x = 0; x < w; ++x) row[x] = std::floor(row[x] / area - shift);
            else
                for (int x = 0; x < w; ++x) row[x] /= area;
        });
    }
}

// Les motifs de Verre sont des cartes de hauteurs comme celles qu'on
// peut charger dans la galerie. La période et la dispersion du déplacement
// sont mesurées sur la mire de coordonnées, y compris après inversion.
Texture glassPattern(int kind)
{
    const int size = kind == 3 ? 111 : 128;
    Texture tile{size, size, std::vector<uint8_t>(static_cast<size_t>(size * size))};
    const auto height = [&](int x, int y) {
        const float u = (static_cast<float>(x) + 0.5f) * (2 * kPi / size);
        const float v = (static_cast<float>(y) + 0.5f) * (2 * kPi / size);
        if (kind == 3) {
            // Cinq paires de rangées de lentilles en quinconce.
            const float a = std::cos(5 * u), b = std::cos(5 * v), z = a * b;
            return 132 + z * (182 - 31 * z * z) - 16 * (a * a + b * b - 1) - 7 * (2 * a * a - 1) * (2 * b * b - 1);
        }
        if (kind == 1) {
            // Les deux lèvres du joint séparent des pavés légèrement ondulés.
            const auto seam = [](int pos) {
                const float f = static_cast<float>(std::abs(pos - 64)), edge = f - 3.6f;
                return 207 * std::exp(-f * f / 46) - 203 * std::exp(-edge * edge / 4.6f) - 13 * std::exp(-f * f / 130);
            };
            const float across = 30 * (std::cos(u) + std::sin(u)) - 6 * std::sin(2 * u);
            const float down = 27 * std::cos(v) - 56 * std::sin(v) + 15 * std::cos(2 * v) + 14 * std::sin(2 * v);
            return 172 + seam(x) + seam(y) + across + down + 6 * std::sin(2 * (u + v));
        }
        const float fine = hash01(x, y, 0, 95) - 0.5f, coarse = hash01(x / 8, y / 8, 2, 95) - 0.5f;
        if (kind == 2) {
            // Les fils de chaîne et de trame croisent le grain de la toile.
            const float warp = std::sin(39 * u + std::sin(2 * v)), weft = std::sin(44 * v + std::cos(2 * u));
            return 97 + 207 * fine + 70 * coarse + 106 * warp + 112 * weft;
        }
        return 127.5f + 247 * fine + 12 * (hash01(x / 2, y / 2, 1, 95) - 0.5f) + 16 * coarse;
    };
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            tile.pixels[y * size + x] = static_cast<uint8_t>(std::clamp(std::round(height(x, y)), 0.f, 255.f));
    return tile;
}

const Texture& glassSource(const Effect& e)
{
    if (e.texture()) return *e.texture();
    static const std::array patterns{glassPattern(0), glassPattern(1), glassPattern(2), glassPattern(3)};
    return patterns[toSize(e.get("texture"))];
}

// Océan : le déplacement grandit bien plus vite que l'Amplitude, et entraîne l'image vers le haut à gauche (#28766)
float oceanAmplitude(const Effect& e)
{
    const float m = e.get("rippleMagnitude") / e.scale;
    return (1.9f * m / (1 + 0.07f * m) + m * m * m * m / 2500) * e.scale; // (#31706)
}
float oceanDrift(const Effect& e)
{
    const float m = e.get("rippleMagnitude") / e.scale;
    return m * m * m / 400 * e.scale;
}

// Le gris donne l’épaisseur traversée. La pente
// donne l’angle d’incidence. Les deux grandeurs influencent le déplacement.
struct GlassTexture {
    int side;
    std::array<double, 256> slope{};

    explicit GlassTexture(const Effect& e) : side(toInt(std::round(e.get("smoothness"))))
    {
        constexpr double ratios[]{0.9999, 0.9975, 0.995, 0.9925, 0.99, 0.985, 0.98, 0.975, 0.97, 0.96, 0.95,
                                  0.94, 0.93, 0.92, 0.91, 0.9, 0.875, 0.85, 0.825, 0.8, 0.75};
        const int level = toInt(std::round(e.get("distortion")));
        const double eta = ratios[level], a = 1 - eta * eta;
        for (int d = 1; d <= 255; ++d) {
            // tan(i - r) avec tan(i) = d et sin(r) = eta * sin(i).
            // Aux frontières entières, fixer le sens de troncature relevé
            // sur les 256 × 256 couples de gris, indépendamment de libm.
            const bool lower = level == 13 || (level == 15 && d == 72) || (level == 16 && d == 64) || (level == 20 && d == 192);
            slope[d] = d * a / (1 + eta * std::sqrt(1 + d * d * a)) + (lower ? -1e-12 : 1e-12);
        }
    }

    int reach() const { return static_cast<int>(255 * slope.back()) + 2 * (side / 2); }

    int offset(int height, int previous) const
    {
        const int v = static_cast<int>(height * slope[std::abs(height - previous)]);
        return height < previous ? -v : v;
    }
};

void glass(Win& win, const Effect& e, const Rect& bounds)
{
    const GlassTexture lens(e);
    const auto& pattern = glassSource(e);
    const Surface surface(e, pattern.w, pattern.h);
    const int margin = 2 * (lens.side / 2);
    auto tile = scaledTexture(pattern, surface.w, surface.h, 255);
    if (e.flag("invert"))
        for (auto& v : tile) v = 255 - v;
    if (margin) {
        // Les deux premières moyennes traversent les raccords du relief.
        const int w = surface.w + 2 * margin, h = surface.h + 2 * margin;
        std::vector<float> padded(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                padded[y * w + x] = tile[surface.index(x - margin, y - margin)];
        squareAverage(padded, w, h, lens.side, 2);
        for (int y = 0; y < surface.h; ++y)
            std::copy_n(&padded[(y + margin) * w + margin], surface.w, &tile[y * surface.w]);
    }

    // Les deux moyennes suivantes portent sur les coordonnées, bornées
    // à zéro avant lissage. Calculer en relatif garde les sommes exactes
    // sur les grands documents. Un côté pair décale le centre de ½ pixel.
    const int x0 = win.x0 - bounds.x - margin, y0 = win.y0 - bounds.y - margin;
    // Au-delà du bord prolongé, les déplacements sont périodiques.
    // Ne stocker qu'une période, même pour une grande image.
    const int left = std::max(0, lens.reach() - (win.x0 - bounds.x));
    const int top = std::max(0, lens.reach() - (win.y0 - bounds.y));
    const int w = std::min(win.w, left + surface.w) + 2 * margin;
    const int h = std::min(win.h, top + surface.h) + 2 * margin;
    const auto offsets = [&](bool vertical) {
        std::vector<float> plane(static_cast<size_t>(w) * h);
        parallelFor(static_cast<size_t>(h), [&](size_t row) {
            const int y = y0 + static_cast<int>(row);
            for (int j = 0; j < w; ++j) {
                const int x = x0 + j;
                const int previous = vertical ? surface.index(x, y - 1) : surface.index(x - 1, y);
                const int d = lens.offset(toInt(tile[surface.index(x, y)]), toInt(tile[previous]));
                plane[row * w + j] = static_cast<float>(std::max(d, vertical ? -y : -x));
            }
        });
        squareAverage(plane, w, h, lens.side, 2, SampleType::U8, lens.side % 2 ? 0.f : 0.5f);
        return plane;
    };
    const auto dx = offsets(false), dy = offsets(true);
    const auto reflect = [](int v, int size) {
        return std::max(0, v < size ? v : size - 1 - (v - (size - 1)));
    };
    Pixels result(win.c.size(), Px{});
    each(win, [&](size_t i, int x, int y) {
        const int col = x - win.x0, row = y - win.y0;
        const int tx = col < left + surface.w ? col : left + (col - left) % surface.w;
        const int ty = row < top + surface.h ? row : top + (row - top) % surface.h;
        const size_t j = static_cast<size_t>(ty + margin) * w + tx + margin;
        const int u = reflect(x - bounds.x + toInt(dx[j]), bounds.w);
        const int v = reflect(y - bounds.y + toInt(dy[j]), bounds.h);
        result[i] = win.at(bounds.x + u, bounds.y + v);
    });
    win.c.swap(result);
}

// Photocopie compare deux échelles sur le même gris. Le papier reste
// visible sur les aplats et seul le côté sombre des contours reçoit l'encre.
void photocopy(Win& win, const Effect& e)
{
    const int radius = toInt(std::round(e.get("detail")));
    const float darkness = e.get("darkness");
    auto fine = sketchGrey(win);

    // Les deux passes du grand flou lisent le prolongement de la source.
    // Prolonger la première passe à la place donne un liseré sur les bords.
    const int w = win.w + 2 * radius, h = win.h + 2 * radius;
    std::vector<float> wide(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const int row = std::clamp(static_cast<int>(y) - radius, 0, win.h - 1);
        const float* src = fine.data() + static_cast<size_t>(row) * win.w;
        float* dst = wide.data() + y * w;
        std::fill_n(dst, radius, src[0]);
        std::copy_n(src, win.w, dst + radius);
        std::fill_n(dst + radius + win.w, radius, src[win.w - 1]);
    });
    squareAverage(wide, w, h, 2 * radius + 1, 2);
    squareAverage(fine, win.w, win.h, 3, 1);
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - win.y0 + radius) * w + (x - win.x0 + radius);
        const float ink = clamp01((wide[j] - fine[i]) * darkness / 255);
        win.c[i] = mix(e.background, e.foreground, ink);
    });
}

// La taille du halo progresse par paliers. Les rayons sont mesurés sur
// une marche noir-blanc pour les 25 valeurs absolues de la galerie.
int neonRadius(int size)
{
    static constexpr int radius[] = {0, 0, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 10, 10, 11, 12, 12, 13, 13, 14};
    return radius[std::clamp(size, 0, 24)];
}

void neonGlow(Win& win, const Effect& e)
{
    const float size = e.get("glowSize"), brightness = e.get("glowBrightness");
    const int radius = toInt(std::round(std::abs(size)));
    auto tone = sketchGrey(win);
    if (size < 0)
        for (auto& v : tone) v = 255 - v;

    // Le premier flou règle la part du papier. Le second diffuse sa
    // limite dans la zone de lueur avant de poser l'encre au premier plan.
    auto paper = tone;
    for (auto& v : paper) v = 255 - v;
    squareAverage(paper, win.w, win.h, 2 * neonRadius(radius) + 1, 2);
    for (auto& v : paper) v = std::min(255.0f, v * brightness / 10);
    auto halo = paper;
    squareAverage(halo, win.w, win.h, 2 * radius + 1, 2);
    each(win, [&](size_t i, int, int) {
        const float amount = clamp01(halo[i] * brightness / (255 * 11.6f));
        const Px glow = mix(e.foreground, e.color, amount);
        win.c[i] = mix(e.foreground, mix(glow, e.background, paper[i] / 255), tone[i] / 255);
    });
}

// Les deux colonnes du pinceau long suivent une diagonale. Le rang est
// calculé séparément sur les trois canaux. Le déplacement d'un pixel
// ne renouvelle qu'une paire, même à la longueur maximale de 50.
struct StrokeHistogram {
    std::array<int, 256> bins{};
    std::array<int, 16> groups{};

    void add(int v, int delta)
    {
        bins[v] += delta;
        groups[v / 16] += delta;
    }
    int select(int rank) const
    {
        int g = 0;
        while (rank >= groups[g]) rank -= groups[g++];
        int v = 16 * g;
        while (rank >= bins[v]) rank -= bins[v++];
        return v;
    }
};

inline int strokeValue(const Px& p) { return strokeByte(std::max({p[0], p[1], p[2]})); }

template <class T, class Sample>
Unzeroed<T> diagonalRank(int w, int h, int length, int rank, int direction, int columns, Sample sample)
{
    constexpr bool mono = std::is_same_v<T, uint8_t>;
    Unzeroed<T> result(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(w + h - 1), [&](size_t line) {
        const int start = static_cast<int>(line);
        int x = start < w ? start : (direction > 0 ? 0 : w - 1);
        int y = std::max(0, start - w + 1);
        std::array<StrokeHistogram, mono ? 1 : 3> hist;
        const auto update = [&](int offset, int delta) {
            const int xx = x + offset * direction - (direction < 0 && length % 2 == 0 ? 1 : 0);
            const int yy = y + offset;
            for (int col = 0; col < columns; ++col) {
                const auto p = sample(xx - col, yy);
                if constexpr (mono) hist[0].add(p, delta);
                else
                    for (size_t c = 0; c < 3; ++c) hist[c].add(strokeByte(p[c]), delta);
            }
        };
        const int begin = -length / 2;
        for (int j = 0; j < length; ++j) update(begin + j, 1);
        for (;;) {
            auto& out = result[static_cast<size_t>(y) * w + x];
            if constexpr (mono) out = static_cast<uint8_t>(hist[0].select(rank));
            else
                for (size_t c = 0; c < 3; ++c) out[c] = static_cast<float>(hist[c].select(rank)) / 255;
            if (y + 1 == h || x + direction < 0 || x + direction == w) break;
            update(begin, -1);
            update(begin + length, 1);
            x += direction;
            ++y;
        }
    });
    return result;
}

template <class T> Unzeroed<T> diagonalRank(const Win& win, int length, int rank, int direction, int margin = 0, int columns = 2)
{
    const auto sample = [&](int x, int y) {
        const auto p = win.at(win.x0 - margin + x, win.y0 - margin + y);
        if constexpr (std::is_same_v<T, uint8_t>) return strokeValue(p);
        else return p;
    };
    return diagonalRank<T>(win.w + 2 * margin, win.h + 2 * margin, length, rank, direction, columns, sample);
}

// L'accentuation en croix lit un pixel supplémentaire autour des traits.
// Les valeurs arrivent sur 255 et la division entière garde le quart
// de niveau observé pour les nettetés impaires.
template <class Source> void sharpenStrokes(Win& win, const Source& source, int sharp)
{
    const int w = win.w + 2;
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - win.y0 + 1) * w + (x - win.x0 + 1);
        for (size_t c = 0; c < 3; ++c) {
            const float p = source[j][c];
            const float d = 4 * p - source[j - 1][c] - source[j + 1][c] - source[j - w][c] - source[j + w][c];
            win.c[i][c] = clamp01(std::floor(p + (static_cast<float>(sharp) * d + 1) / 4) / 255);
        }
    });
}

void crosshatch(Win& win, const Effect& e)
{
    const int length = toInt(std::round(e.get("strokeLength")));
    const int sharp = 2 * toInt(std::round(e.get("sharpness")));
    const int passes = toInt(std::round(e.get("strength")));
    const int radius = length / 2 + 2;
    const int rank = length / 2 - 1;
    const int x0 = win.x0, y0 = win.y0, width = win.w, height = win.h;
    // Le premier passage déborde de la marge que reliront les suivants.
    // Ne jamais recopier un bord déjà accentué pour remplir cette marge.
    for (int pass = 0; pass < passes; ++pass) {
        const int border = (passes - pass - 1) * radius;
        const int margin = border + 2 - (x0 - win.x0);
        const int w = width + 2 * border + 4, h = height + 2 * border + 4;
        auto down = diagonalRank<Px>(win, length, rank, 1, margin, 1);
        auto up = diagonalRank<Px>(win, length, rank, -1, margin, 1);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            for (size_t i = y * w; i < (y + 1) * w; ++i)
                for (size_t c = 0; c < 3; ++c)
                    down[i][c] = static_cast<float>((strokeByte(down[i][c]) + strokeByte(up[i][c])) / 2);
        });
        // Le mélange des diagonales précède la moyenne sur 2 × 2.
        parallelFor(static_cast<size_t>(h - 2), [&](size_t y) {
            for (int x = 0; x < w - 2; ++x) {
                const size_t i = (y + 1) * w + x + 1;
                for (size_t c = 0; c < 3; ++c) {
                    const float sum = down[i][c] + down[i - 1][c] + down[i - w][c] + down[i - w - 1][c];
                    up[y * (w - 2) + x][c] = std::floor(sum / 4);
                }
            }
        });
        win.x0 = x0 - border;
        win.y0 = y0 - border;
        win.w = w - 4;
        win.h = h - 4;
        win.c.resize(static_cast<size_t>(win.w) * win.h);
        sharpenStrokes(win, up, sharp);
    }
}

// Les deux diagonales sont arrondies séparément avant l'accentuation.
// Dans Contour encré, la contribution descendante est aussi modulée
// avant le mélange. Le second arrondi est visible sur les tons moyens.
template <bool ink, class Mask> void directionalStrokes(Win& win, int length, int sharp, Mask descending)
{
    const int w = win.w + 2, h = win.h + 2;
    auto down = diagonalRank<Px>(win, length, length - 1, 1, 1);
    {
        const auto up = diagonalRank<Px>(win, length, length - 1, -1, 1);
        parallelFor(static_cast<size_t>(h), [&](size_t row) {
            for (int x = 0; x < w; ++x) {
                const int weight = descending(x, static_cast<int>(row));
                const size_t i = row * w + x;
                for (size_t c = 0; c < 3; ++c) {
                    const int a = (strokeByte(up[i][c]) * (255 - weight) + 127) / 255;
                    int b = (strokeByte(down[i][c]) * weight + 127) / 255;
                    if constexpr (ink) b = (b * weight + 127) / 255;
                    down[i][c] = static_cast<float>(a + b);
                }
            }
        });
    }
    sharpenStrokes(win, down, sharp);
}

// La balance affecte les tons sombres à la diagonale montante. Le masque
// de direction est lissé sur 3 × 3, puis les deux contributions sont
// arrondies séparément avant l'accentuation en croix.
void angledStrokes(Win& win, const Effect& e)
{
    const int length = toInt(std::round(e.get("strokeLength")));
    // À 100 %, les deux derniers gris restent sur la diagonale descendante.
    const int threshold = 3 * (std::min(254, toInt(e.get("directionBalance") * 255 / 100)) - 1);
    const int sharp = toInt(std::round(e.get("sharpness")));
    const int w = win.w + 4, h = win.h + 4;
    std::vector<uint8_t> dark(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t row) {
        for (int x = 0; x < w; ++x) {
            const auto p = win.at(win.x0 + x - 2, win.y0 + static_cast<int>(row) - 2);
            dark[row * w + x] = strokeByte(p[0]) + strokeByte(p[1]) + strokeByte(p[2]) <= threshold;
        }
    });
    directionalStrokes<false>(win, length, sharp, [&](int x, int y) {
        int count = 0;
        for (int j = 0; j < 3; ++j) {
            const auto* p = dark.data() + static_cast<size_t>(y + j) * w + x;
            count += p[0] + p[1] + p[2];
        }
        return 255 - (255 * count + 8) / 9;
    });
}

// Une colonne entre dans le carré à chaque pas et une autre en sort.
// Pinceau à sec compare aussi la médiane à la moyenne du même carré.
template <class Write> void squareHistogram(const std::vector<uint8_t>& src, int w, int h, int side, Write write)
{
    const int stride = w + side - 1;
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        StrokeHistogram hist;
        int sum = 0;
        const auto update = [&](int x, int delta) {
            for (int j = 0; j < side; ++j) {
                const int v = src[(y + j) * stride + x];
                hist.add(v, delta);
                sum += v * delta;
            }
        };
        for (int x = 0; x < side - 1; ++x) update(x, 1);
        for (int x = 0; x < w; ++x) {
            update(x + side - 1, 1);
            write(y * w + x, hist, sum);
            update(x, -1);
        }
    });
}

std::vector<uint8_t> squareRank(const std::vector<uint8_t>& src, int w, int h, int side, int rank)
{
    std::vector<uint8_t> result(static_cast<size_t>(w) * h);
    squareHistogram(src, w, h, side, [&](size_t i, const StrokeHistogram& hist, int) {
        result[i] = static_cast<uint8_t>(hist.select(rank));
    });
    return result;
}

// Le rang se calcule sur la source prolongée. Prolonger la sortie
// elle-même changerait les contours qui touchent un bord de l'image.
template <class Value> std::vector<uint8_t> paddedPlane(const Win& win, int side, int margin, Value value, int passes = 1)
{
    const int w = win.w + 2 * margin, h = win.h + 2 * margin;
    // Deux passages pairs décalent chacun le centre d'un demi-pixel.
    const int stride = w + passes * (side - 1), rows = h + passes * (side - 1);
    const int pad = margin + passes * (side / 2);
    std::vector<uint8_t> src(static_cast<size_t>(stride) * rows);
    parallelFor(static_cast<size_t>(rows), [&](size_t y) {
        const auto* row = win.c.data() + static_cast<size_t>(std::clamp(static_cast<int>(y) - pad, 0, win.h - 1)) * win.w;
        for (int x = 0; x < stride; ++x) src[y * stride + x] = static_cast<uint8_t>(value(row[std::clamp(x - pad, 0, win.w - 1)]));
    });
    return src;
}

std::vector<uint8_t> rankPlane(const Win& win, size_t channel, int side, int rank, int margin, int secondRank = -1)
{
    auto src = paddedPlane(win, side, margin, [=](const Px& p) { return strokeByte(p[channel]); }, secondRank < 0 ? 1 : 2);
    if (side == 1) return src;
    const int w = win.w + 2 * margin, h = win.h + 2 * margin;
    if (secondRank < 0) return squareRank(src, w, h, side, rank);
    auto first = squareRank(src, w + side - 1, h + side - 1, side, rank);
    return squareRank(first, w, h, side, secondRank);
}

// Le choix du côté clair se fait sur un seul plan. Pinceau à sec et
// Aquarelle déposent ensuite les trois canaux, Fresque la valeur seule.
template <class Read, class Write>
void brushPigment(const Effect& e, int w, int h, int channels, Read read, Write write)
{
    const bool wash = e.filter == Watercolor;
    const int size = wash ? 7 : 5 + toInt(std::round(e.get("brushSize")));
    const int detail = toInt(std::round(e.get("brushDetail"))) - (wash ? 1 : 0);
    const int side = 15 - detail;
    // Rangs de départ et de fin mesurés sur des mires à niveaux distincts,
    // par détail croissant. La texture 3 garde les deux extrêmes.
    struct Ranks { int low, high; };
    static constexpr Ranks fine[] = {{44, 179}, {38, 156}, {33, 134}, {28, 114}, {23, 96}, {19, 79}, {15, 64}, {12, 50}, {9, 39}, {6, 28}, {4, 19}, {2, 12}, {1, 6}, {1, 2}};
    static constexpr Ranks coarse[] = {{22, 201}, {19, 175}, {17, 151}, {14, 128}, {12, 108}, {9, 89}, {8, 72}, {6, 56}, {4, 44}, {3, 31}, {2, 21}, {1, 13}, {1, 7}, {0, 2}};
    const int texture = toInt(std::round(e.get("texture")));
    const auto ranks = texture == 1 ? fine[detail] : texture == 2 ? coarse[detail] : Ranks{0, side * side - 1};

    // L'égalité entre médiane et moyenne conserve le côté sombre.
    std::vector<uint8_t> light(static_cast<size_t>(w) * h);
    const int n = size * size;
    squareHistogram(read(size, -1), w, h, size, [&](size_t i, const StrokeHistogram& hist, int sum) {
        light[i] = hist.select((n - 1) / 2) * n > sum;
    });
    for (int c = 0; c < channels; ++c) {
        squareHistogram(read(side, c), w, h, side, [&](size_t i, const StrokeHistogram& hist, int) {
            write(i, c, static_cast<uint8_t>(hist.select(light[i] ? ranks.high : ranks.low)));
        });
    }
}

template <class Write> void colorPigment(const Win& win, const Effect& e, int margin, Write write)
{
    const auto read = [&](int side, int channel) {
        if (channel < 0) return paddedPlane(win, side, margin, sketchTone);
        return paddedPlane(win, side, margin, [=](const Px& p) { return strokeByte(p[channel]); });
    };
    brushPigment(e, win.w + 2 * margin, win.h + 2 * margin, 3, read, write);
}

void dryBrush(Win& win, const Effect& e)
{
    colorPigment(win, e, 0, [&](size_t i, size_t c, uint8_t v) { win.c[i][c] = static_cast<float>(v) / 255; });
}

// La brosse simple retient les tons clairs du voisinage. La taille
// commande son diamètre, indépendamment de la finition choisie.
void paintDaubs(Win& win, const Effect& e)
{
    const int size = toInt(std::round(e.get("brushSize")));
    // Garder les quatre cinquièmes de l'effectif entier, puis prendre
    // le dernier de ces échantillons. À 4 × 4, c'est le douzième sur 16.
    const int rank = std::max(0, 4 * size * size / 5 - 1);
    const float sharp = e.get("sharpness") / 4;
    const auto brush = e.choice("brushType");
    const bool simple = brush == "simple";
    // Scintillement resserre les plages claires avec un second passage
    // du même diamètre dans les tons sombres, avant les deux accentuations.
    const bool sparkle = brush == "sparkle";
    const int secondRank = sparkle ? (size * size - 1) / 5 : -1;
    const int margin = simple ? 1 : sparkle ? 3 : 4;
    const int w = win.w + 2 * margin, h = win.h + 2 * margin;
    for (size_t c = 0; c < 3; ++c) {
        const auto paint = rankPlane(win, c, size, rank, margin, secondRank);
        // Les brosses composées accentuent une première fois à gain fixe.
        // Écrêter avant le passage réglable conserve les noirs et les blancs.
        const auto sharpen = [](const std::vector<uint8_t>& src, int width, int height, float gain) {
            std::vector<uint8_t> result(static_cast<size_t>(width - 2) * (height - 2));
            parallelFor(static_cast<size_t>(height - 2), [&](size_t y) {
                for (int x = 0; x < width - 2; ++x) {
                    const size_t j = (y + 1) * width + x + 1;
                    const int d = 4 * src[j] - src[j - 1] - src[j + 1] - src[j - width] - src[j + width];
                    const float value = src[j] + gain * static_cast<float>(d);
                    result[y * (width - 2) + x] = static_cast<uint8_t>(std::clamp(toInt(std::floor(value + 0.25f)), 0, 255));
                }
            });
            return result;
        };
        auto finish = sharpen(paint, w, h, simple ? sharp : 1);
        if (simple) {
            for (size_t i = 0; i < finish.size(); ++i) win.c[i][c] = static_cast<float>(finish[i]) / 255;
            continue;
        }
        finish = sharpen(finish, w - 2, h - 2, sharp);
        const int width = w - 4;
        if (brush == "wideSharp") {
            each(win, [&](size_t i, int x, int y) {
                const size_t j = static_cast<size_t>(y - win.y0 + 2) * width + (x - win.x0 + 2);
                const int sum = finish[j] + finish[j - 1] + finish[j - width] + finish[j - width - 1];
                win.c[i][c] = static_cast<float>(sum / 4) / 255;
            });
            continue;
        }
        // Sur le carré de 3 × 3, le deuxième ton le plus clair
        // conserve les reflets tout en écartant un pic isolé.
        const int level = sparkle ? 7 : brush == "lightRough" ? 19 : brush == "darkRough" ? 4 : 12;
        const auto result = squareRank(finish, win.w, win.h, sparkle ? 3 : 5, level);
        for (size_t i = 0; i < result.size(); ++i) win.c[i][c] = static_cast<float>(result[i]) / 255;
    }
}

// Sur les mires de la galerie, le passage par TSV arrondit la saturation
// à l'octet et découpe la teinte en secteurs de 43 unités. Même à valeur
// inchangée, les primaires peuvent bouger de quelques niveaux.
Px galleryTint(const Px& p, int value)
{
    const int r = strokeByte(p[0]), g = strokeByte(p[1]), b = strokeByte(p[2]);
    const int peak = std::max({r, g, b}), delta = peak - std::min({r, g, b});
    const int level = std::clamp(value, 0, 255);
    const float v = static_cast<float>(level);
    if (delta == 0) return grey(v / 255);
    const int saturation = (255 * delta + peak / 2) / peak;
    int hue = peak == r ? 43 * (g - b) / delta
            : peak == g ? 85 + 43 * (b - r) / delta
                        : 170 + 43 * (r - g) / delta;
    if (hue < 0) hue += 256;
    const int offset = (hue % 43) * 6;
    const float low = static_cast<float>((level * (255 - saturation)) >> 8);
    const float down = static_cast<float>((level * (65535 - saturation * offset)) >> 16);
    const float up = static_cast<float>((level * (65535 - saturation * (255 - offset))) >> 16);
    Px rgb;
    switch (hue / 43) {
    case 0: rgb = {v, up, low}; break;
    case 1: rgb = {down, v, low}; break;
    case 2: rgb = {low, v, up}; break;
    case 3: rgb = {low, down, v}; break;
    case 4: rgb = {up, low, v}; break;
    default: rgb = {v, low, down}; break;
    }
    return map(rgb, [](float c) { return c / 255; });
}

// Gains mesurés en dixièmes sur des marches horizontales, relief 0 à 25.
int paperGain(const Effect& e)
{
    static constexpr int gains[] = {0, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 20, 25, 30, 35, 40, 50, 60, 70, 80, 90, 100};
    return gains[toInt(std::round(e.get("relief")))];
}

template <class Height> int paperShade(const Win& win, int x, int y, int gain, Height height)
{
    if (!gain) return 0;
    const int col = x - win.x0, row = y - win.y0;
    // Arrondir les deux sommes séparément avant la soustraction.
    const auto strip = [&](int line) {
        const size_t start = static_cast<size_t>(line) * win.w;
        const int sum = height(start + std::max(0, col - 1)) + height(start + col) + height(start + std::min(win.w - 1, col + 1));
        return (sum * gain + 5) / 10;
    };
    return strip(std::min(win.h - 1, row + 1)) - strip(std::max(0, row - 1));
}

// Papier gaufré. La balance sépare deux hauteurs de papier. Le grain
// intervient avant le relief, qui compare les lignes du dessus et du dessous.
void notePaper(Win& win, const Effect& e)
{
    const int threshold = std::min(254, toInt(std::round(e.get("imageBalance"))) * 255 / 50);
    const int grain = toInt(std::round(e.get("graininess")));
    const int gain = paperGain(e);
    struct Paper { uint8_t height; bool ink; };
    std::vector<Paper> sheet(win.c.size());
    each(win, [&](size_t i, int x, int y) {
        const bool ink = sketchTone(win.c[i]) < threshold;
        const int base = ink ? 179 : 255;
        const int noise = grain ? toInt(256 * hash01(x, y, 0, 161)) : 0;
        const int height = base - (base * grain + 50) / 100 + (noise * grain + 50) / 100;
        sheet[i] = {static_cast<uint8_t>(height), ink};
    });
    each(win, [&](size_t i, int x, int y) {
        const int value = sheet[i].height + paperShade(win, x, y, gain, [&](size_t k) { return sheet[k].height; });
        win.c[i] = galleryTint(sheet[i].ink ? e.foreground : e.background, value);
    });
}

// Niveau le plus fréquent dans un carré. En cas d'égalité, garder le
// premier niveau (le plus sombre). La source comprend déjà la marge
// nécessaire, qui est consommée à chaque passage.
std::vector<uint8_t> localMode(const std::vector<uint8_t>& src, int w, int h, int side)
{
    const int stride = w + side - 1;
    std::vector<uint8_t> out(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        std::array<int, 256> counts{};
        for (int j = 0; j < side; ++j)
            for (int x = 0; x < side; ++x) ++counts[src[(y + j) * stride + x]];
        int best = 0;
        bool search = true;
        for (int x = 0; x < w; ++x) {
            if (x != 0) {
                for (int j = 0; j < side; ++j) {
                    const auto* row = src.data() + (y + j) * stride + x - 1;
                    const int a = row[0], b = row[side];
                    if (a == b) continue;
                    --counts[a];
                    ++counts[b];
                    if (a == best) search = true;
                    if (counts[b] > counts[best] || (counts[b] == counts[best] && b < best)) best = b;
                }
            }
            if (search) {
                best = static_cast<int>(std::max_element(counts.begin(), counts.end()) - counts.begin());
                search = false;
            }
            out[y * w + x] = static_cast<uint8_t>(best);
        }
    });
    return out;
}

// Chaque canal est lu en entier avant sa réécriture. La destination
// peut donc être la source, ou une fenêtre élargie pour l'adoucissement.
void averageColors(const Win& win, Win& color, int size, int passes = 1)
{
    Plane channel(color.c.size());
    for (size_t c = 0; c < 3; ++c) {
        each(color, [&](size_t i, int x, int y) {
            channel[i] = static_cast<float>(strokeByte(win.at(x, y)[c]));
        });
        squareAverage(channel, color.w, color.h, size, passes);
        each(color, [&](size_t i, int, int) { color.c[i][c] = channel[i] / 255; });
    }
}

void paletteKnife(Win& win, const Effect& e)
{
    const int size = toInt(std::round(e.get("strokeSize")));
    const int passes = 4 - toInt(std::round(e.get("strokeDetail")));
    const int softness = toInt(std::round(e.get("softness")));
    const int margin = softness > 0 ? 1 : 0;
    const int w = win.w + 2 * margin, h = win.h + 2 * margin;
    auto value = paddedPlane(win, size, margin, strokeValue, passes);
    for (int pass = passes - 1; pass >= 0 && size > 1; --pass) {
        const int extra = pass * (size - 1);
        value = localMode(value, w + extra, h + extra, size);
    }
    // La couleur provient d'une seule moyenne des canaux de la source,
    // quel que soit le nombre de passages sur la valeur.
    Win color{win.x0 - margin, win.y0 - margin, w, h, Pixels(value.size(), Px{})};
    averageColors(win, color, size);
    each(color, [&](size_t i, int, int) { color.c[i] = galleryTint(color.c[i], value[i]); });
    if (softness == 0) {
        win.c.swap(color.c);
        return;
    }
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - color.y0) * w + (x - color.x0);
        for (size_t c = 0; c < 3; ++c) {
            const auto v = [&](size_t k) { return strokeByte(color.c[k][c]); };
            const int sum = (11 - softness) * v(j) + v(j - 1) + v(j + 1) + v(j - w) + v(j + w);
            win.c[i][c] = static_cast<float>(sum / (15 - softness)) / 255;
        }
    });
}

void galleryEdges(Win& win, const Effect& e)
{
    const int width = toInt(std::round(e.get("edgeWidth")));
    const int side = toInt(std::round(e.get("smoothness")));
    const int brightness = toInt(std::round(e.get("edgeBrightness")));
    const int margin = (width + 1) / 2, w = win.w + 2 * margin, h = win.h + 2 * margin;
    // Séparer les axes évite de relire tout le carré à chaque pixel.
    struct Range { uint8_t low, high; };
    std::vector<Range> rows(static_cast<size_t>(win.w) * h);
    const auto ranges = [&](const std::vector<uint8_t>& plane, auto write) {
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            for (int x = 0; x < win.w; ++x) {
                const auto* p = plane.data() + y * w + x;
                const auto [low, high] = std::minmax_element(p, p + width + 1);
                rows[y * win.w + x] = {*low, *high};
            }
        });
        each(win, [&](size_t i, int, int) {
            auto [low, high] = rows[i];
            for (int j = 1; j <= width; ++j) {
                const auto& row = rows[i + static_cast<size_t>(j) * win.w];
                low = std::min(low, row.low);
                high = std::max(high, row.high);
            }
            write(i, high - low);
        });
    };
    // Contour lumineux mesure l'étendue de chaque canal. Contour accentué
    // mesure celle de la valeur après avoir lissé les canaux séparément.
    std::vector<uint8_t> tone;
    for (size_t c = 0; c < 3; ++c) {
        auto plane = rankPlane(win, c, side, (side * side - 1) / 2, margin);
        if (e.filter == GlowingEdges) {
            ranges(plane, [&](size_t i, int range) {
                win.c[i][c] = static_cast<float>(std::min(255, (range * brightness + 1) / 2)) / 255;
            });
            continue;
        }
        each(win, [&](size_t i, int x, int y) {
            const size_t j = static_cast<size_t>(y - win.y0 + margin) * w + (x - win.x0 + margin);
            win.c[i][c] = static_cast<float>(plane[j]) / 255;
        });
        if (c == 0) tone.swap(plane);
        else
            for (size_t i = 0; i < tone.size(); ++i) tone[i] = std::max(tone[i], plane[i]);
    }
    if (e.filter == AccentedEdges) {
        ranges(tone, [&](size_t i, int range) {
            const int change = (range * std::abs(brightness - 25) + 2) / 4;
            win.c[i] = galleryTint(win.c[i], strokeValue(win.c[i]) + (brightness < 25 ? -change : change));
        });
    }
}

int toneAtRank(const std::array<size_t, 256>& counts, size_t rank)
{
    for (int v = 0; v < 256; ++v) {
        if (rank < counts[v]) return v;
        rank -= counts[v];
    }
    return 255;
}

int toneQuantile(const std::array<size_t, 256>& counts, size_t total, float percent)
{
    return toneAtRank(counts, static_cast<size_t>(static_cast<double>(total - 1) * percent / 100));
}

// Retirer le nombre entier de pixels indiqué à chaque extrémité.
// Sur une petite mire les deux seuils peuvent tomber sur des tons
// différents à 50 %. L'arrondi à l'octet suit le calcul de la pente.
template <class Source, class Value>
std::array<uint8_t, 256> toneRamp(const Source& src, Value value, float dark, float light)
{
    std::array<size_t, 256> counts{};
    for (const auto& p : src) ++counts[value(p)];
    const auto trim = [&](float pct) { return static_cast<size_t>(static_cast<double>(src.size()) * pct / 100); };
    const int low = std::min(254, toneAtRank(counts, trim(dark)));
    const int high = toneAtRank(counts, src.size() - 1 - trim(light));
    const double slope = 255.0 / std::max(1, high - low);
    std::array<uint8_t, 256> ramp{};
    for (int v = low + 1; v <= 255; ++v)
        ramp[v] = static_cast<uint8_t>(std::min(255.0, slope * (v - low) + 0.5));
    return ramp;
}

// Le contraste porte sur la valeur TSV après le tracé. Même à intensité
// nulle, les extrémités de la gamme se calent sur les tons présents.
template <class Source> void strokeLevels(Source& pixels, float dark, float light)
{
    using T = typename Source::value_type;
    const auto value = [](const T& p) {
        if constexpr (std::is_same_v<T, float>) return strokeByte(p);
        else return strokeValue(p);
    };
    std::array<size_t, 256> counts{};
    for (const T& p : pixels) ++counts[value(p)];
    const auto quantile = [&](float percent) { return toneQuantile(counts, pixels.size(), percent); };
    const int low = std::min(254, quantile(dark)), high = quantile(100 - light);
    if (low == 0 && high == 255) return;
    std::array<float, 256> scale{};
    for (int v = 1; v <= 255; ++v) {
        const float tone = clamp01(static_cast<float>(v - low) / static_cast<float>(std::max(1, high - low)));
        scale[v] = 255 * tone / static_cast<float>(v);
    }
    for (auto& pixel : pixels) {
        const float k = scale[value(pixel)];
        if constexpr (std::is_same_v<T, float>) pixel = clamp01(k * pixel);
        else pixel = map(pixel, [k](float v) { return clamp01(k * v); });
    }
}

// Dans la galerie, les deux contributions sont arrondies séparément.
// Cette différence apparaît avec une encre ou un papier colorés.
uint8_t galleryMixByte(int a, int b, int amount)
{
    const int first = (a * (255 - amount) + 127) / 255;
    const int second = (b * amount + 127) / 255;
    return static_cast<uint8_t>(first + second);
}

Px galleryMix(const Px& a, const Px& b, int amount)
{
    Px out;
    for (size_t c = 0; c < 3; ++c)
        out[c] = static_cast<float>(galleryMixByte(strokeByte(a[c]), strokeByte(b[c]), amount)) / 255;
    return out;
}

// Les 256 mélanges de l'encre et du papier d'un effet
struct InkRamp {
    std::array<Px, 256> tones;
    explicit InkRamp(const Effect& e)
    {
        for (int i = 0; i < 256; ++i) tones[static_cast<size_t>(i)] = galleryMix(e.foreground, e.background, i);
    }
    const Px& operator[](int amount) const { return tones[static_cast<size_t>(amount)]; }
};

// La trame alterne des bandes de largeur impaire. À chaque pixel,
// l'encre prend 40 ou 84 niveaux sur une mire blanche. Prolonger la
// source et continuer le motif dans la marge avant les deux lissages.
void halftone(Win& win, const Effect& e, const Rect& bounds, SampleType sample)
{
    const int size = toInt(std::round(e.get("size")));
    const int pitch = 2 * size + 1;
    const int side = std::max(3, size | 1);
    const int pad = side - 1, w = win.w + 2 * pad, h = win.h + 2 * pad;
    const auto kind = e.choice("patternType");
    const bool circles = kind == "circle", dots = kind == "dot";
    const bool bytes = sample == SampleType::U8;
    auto values = sketchGrey(win, pad, sample);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const int row = win.y0 - bounds.y + static_cast<int>(y) - pad;
        for (int x = 0; x < w; ++x) {
            const int col = win.x0 - bounds.x + x - pad;
            bool light;
            if (circles) {
                const double r = std::hypot(col - 0.5 * bounds.w, row - 0.5 * bounds.h);
                light = static_cast<int>(r / pitch + 0.5) % 2 == 0;
            } else {
                light = ((row / pitch) % 2 != 0) != (dots && (col / pitch) % 2 != 0);
            }
            float& v = values[y * w + x];
            v = v * (light ? 84.f : 40.f) / 255;
            if (bytes) v = std::round(v);
        }
    });
    squareAverage(values, w, h, side, 2, sample);
    for (int y = 0; y < win.h; ++y)
        std::copy_n(values.data() + static_cast<size_t>(y + pad) * w + pad, win.w, values.data() + static_cast<size_t>(y) * win.w);
    values.resize(win.c.size());
    const float contrast = e.get("contrast");
    const auto [low, high] = std::minmax_element(values.begin(), values.end());
    if (*low == *high) {
        for (auto& p : win.c) p = mix(e.foreground, e.background, (p[0] + p[1] + p[2]) / 3);
    } else if (bytes) {
        const auto levels = toneRamp(values, [](float v) { return toInt(v); }, contrast, contrast);
        each(win, [&](size_t i, int, int) {
            win.c[i] = galleryMix(e.foreground, e.background, levels[toInt(values[i])]);
        });
    } else {
        // En 16 et 32 bits, déterminer les deux seuils sur les valeurs
        // réelles de la trame, sans convertir les tons en octets.
        auto sorted = values;
        const size_t trim = static_cast<size_t>(static_cast<double>(sorted.size()) * contrast / 100);
        const auto quantile = [&](size_t rank) {
            std::nth_element(sorted.begin(), sorted.begin() + static_cast<ptrdiff_t>(rank), sorted.end());
            return sorted[rank];
        };
        const float black = quantile(trim);
        const float white = quantile(sorted.size() - trim - 1);
        each(win, [&](size_t i, int, int) {
            const float light = white > black ? clamp01((values[i] - black) / (white - black)) : (values[i] > black ? 1.f : 0.f);
            win.c[i] = mix(e.foreground, e.background, light);
        });
    }
}

// Lueur diffuse. Un premier carré mesure le gris. L'intensité amplifie
// ce ton et l'atténuation agit sur son complément. Le second carré
// diffuse le masque avant le grain et la mise en couleur.
constexpr int diffuseRadius = 12;

void diffuseGlow(Win& win, const Effect& e, const Rect& bounds, const FloatImage& px)
{
    static constexpr double gain[] = {0, 0.75, 1, 1.05, 1.1, 1.15, 1.2, 1.25, 1.3, 1.35, 1.4,
                                      1.45, 1.5, 1.6, 1.7, 1.8, 2, 2.5, 3, 3.5, 4};
    static constexpr double attenuation[] = {0, 0.25, 0.5, 0.75, 0.9, 1, 1.1, 1.2, 1.3, 1.4, 1.5,
                                             1.6, 1.7, 1.8, 1.9, 2, 2.25, 2.5, 3, 3.5, 4};
    const double light = gain[toInt(std::round(e.get("glowAmount")))];
    const double clear = attenuation[toInt(std::round(e.get("clearAmount")))];
    const int grain = toInt(std::round(e.get("graininess")));
    std::array<float, 256> curve;
    for (int v = 0; v <= 255; ++v) {
        const int bright = std::min(255, static_cast<int>(light * v + 0.5));
        curve[v] = static_cast<float>(std::max(0, 255 - static_cast<int>(clear * (255 - bright) + 0.5)));
    }
    const int w = win.w + 2 * diffuseRadius, h = win.h + 2 * diffuseRadius;
    constexpr int side = 2 * diffuseRadius + 1;
    std::vector<float> mask;
    if (light && clear) {
        // La deuxième passe lit le masque calculé au-delà du bord avec
        // le gris prolongé de la source, comme dans Photocopie.
        mask.resize(static_cast<size_t>(w) * h);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            const int row = std::clamp(static_cast<int>(y) - diffuseRadius, 0, win.h - 1);
            const auto* src = win.c.data() + static_cast<size_t>(row) * win.w;
            for (int x = 0; x < w; ++x)
                mask[y * w + x] = static_cast<float>(sketchTone(src[std::clamp(x - diffuseRadius, 0, win.w - 1)]));
        });
        // La couleur cachée d'un pixel transparent ne luit pas sur ses voisins : chaque pixel compte
        // selon son opacité. Une opacité partout égale ne change rien (PhotoCraft #28660).
        std::vector<float> cover, weight;
        // Une couleur de 32 bits qui n'est pas un nombre ne compte pas non plus (PhotoCraft #28679)
        const auto alphaAt = [&](size_t i) {
            const float a = px[4 * i + 3];
            return a > 0 && std::isfinite(win.c[i][0] + win.c[i][1] + win.c[i][2]) ? std::min(a, 1.0f) : 0.0f;
        };
        for (size_t i = 1; i < win.c.size() && cover.empty(); ++i)
            if (alphaAt(i) != alphaAt(0)) cover.resize(mask.size());
        if (!cover.empty()) {
            parallelFor(static_cast<size_t>(h), [&](size_t y) {
                const size_t row = static_cast<size_t>(std::clamp(static_cast<int>(y) - diffuseRadius, 0, win.h - 1)) * win.w;
                for (int x = 0; x < w; ++x) cover[y * w + x] = alphaAt(row + static_cast<size_t>(std::clamp(x - diffuseRadius, 0, win.w - 1)));
            });
            weight = cover;
            squareAverage(weight, w, h, side, 1, SampleType::F32);
        }
        const auto average = [&] {
            if (cover.empty()) return squareAverage(mask, w, h, side, 1);
            for (size_t i = 0; i < mask.size(); ++i) mask[i] *= cover[i];
            squareAverage(mask, w, h, side, 1, SampleType::F32);
            for (size_t i = 0; i < mask.size(); ++i)
                mask[i] = weight[i] > 0 ? std::clamp(std::floor(mask[i] / weight[i] + 1e-3f), 0.0f, 255.0f) : 0.0f;
        };
        average();
        for (auto& v : mask) v = curve[static_cast<int>(v)];
        average();
    }
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - win.y0 + diffuseRadius) * w + (x - win.x0 + diffuseRadius);
        const int noise = grain ? toInt(256 * hash01(x - bounds.x, y - bounds.y, 0, 101)) - 128 : 0;
        const int base = static_cast<int>(mask.empty() ? curve[0] : mask[j]);
        const int amount = std::clamp(base + noise * grain / 20, 0, 255);
        if (amount) win.c[i] = galleryMix(win.c[i], e.background, amount);
    });
}

// Grain photo. La zone de lumière déplace une plage de 35 points
// de centile sur la valeur TSV de l'image avant l'ajout du grain.
void filmGrain(Win& win, const Effect& e, const Rect& bounds)
{
    const int grain = toInt(std::round(e.get("grain")));
    const double intensity = std::round(e.get("intensity")) / 10.0;
    std::array<int, 256> extra{};
    if (intensity > 0) {
        std::array<size_t, 256> counts{};
        for (const Px& p : win.c) ++counts[strokeValue(p)];
        const float start = 60 - 2.75f * std::round(e.get("highlightArea"));
        const int low = std::min(254, toneQuantile(counts, win.c.size(), start));
        const int high = toneQuantile(counts, win.c.size(), start + 35);
        const int span = std::max(1, high - low);
        for (int v = low + 1; v <= 255; ++v) {
            // Le contraste est arrondi à l'octet avant de régler l'intensité.
            const int light = std::min(255, ((v - low) * 255 + span / 2) / span);
            extra[v] = static_cast<int>(light * intensity + 0.5);
        }
    }
    each(win, [&](size_t i, int x, int y) {
        const int v = strokeValue(win.c[i]);
        const int noise = grain ? toInt(256 * hash01(x - bounds.x, y - bounds.y, 0, 31)) : 0;
        const int level = (v * (20 - grain) + noise * grain + 10) / 20;
        win.c[i] = galleryTint(win.c[i], level + extra[v]);
    });
}

// Craie/Fusain. Chaque outil prend ses seuils dans l'histogramme du
// document. Les deux plages peuvent se recouvrir. Le fusain est déposé
// par-dessus la craie, particulièrement visible à forte pression.
void chalkCharcoal(Win& win, const Effect& e, const Rect& bounds)
{
    std::array<size_t, 256> counts{};
    for (const Px& pixel : win.c) ++counts[sketchTone(pixel)];
    const auto level = [&](float percent) { return toneQuantile(counts, win.c.size(), percent); };
    const int black = level(5), white = level(95);
    const int dark = level(20 + 3 * std::round(e.get("charcoalArea")));
    const int light = level(80 - 3 * std::round(e.get("chalkArea")));
    const float pressure = (1 + std::round(e.get("strokePressure"))) * 0.5f;
    struct Marks { float coal, chalk; };
    std::array<Marks, 256> scale;
    for (int v = 0; v < 256; ++v) {
        scale[v] = {clamp01(float(dark - v) / std::max(1, dark - black)),
                    clamp01(float(v - light) / std::max(1, white - light))};
    }
    std::vector<Marks> paper(win.c.size());
    each(win, [&](size_t i, int, int) { paper[i] = scale[sketchTone(win.c[i])]; });
    each(win, [&](size_t i, int x, int y) {
        const int col = x - win.x0, row = y - win.y0;
        const auto mark = [&](int dx, int dy) {
            const int j = std::clamp(row + dy, 0, win.h - 1);
            return paper[static_cast<size_t>(j) * win.w + std::clamp(col + dx, 0, win.w - 1)];
        };
        // Les traits sombres descendent vers la droite. La craie monte
        // et s'étale plus loin. Les poids suivent la progression du trait
        // au bord d'une marche de gris de la série 17.
        const auto [baseDark, baseLight] = paper[i];
        float coal = baseDark, chalk = baseLight;
        constexpr float down[] = {0.25f, 0.22f, 0.33f, 0.06f};
        constexpr float up[] = {0.09f, 0.09f, 0.13f, 0.21f, 0.21f, 0.12f};
        for (int d = 1; d <= 4; ++d)
            coal += down[d - 1] * (std::max({baseDark, mark(-d, -d).coal, mark(d, d).coal}) - baseDark);
        for (int d = 1; d <= 6; ++d)
            chalk += up[d - 1] * (std::max({baseLight, mark(-d, d).chalk, mark(d, -d).chalk}) - baseLight);

        // Sur les aplats, la couverture varie par quarts pour le fusain
        // et par neuvièmes pour la craie. Le grain suit chaque diagonale.
        const int u = x - bounds.x, v = y - bounds.y;
        const float a = strokes(u, v, {1, 1}, 5.f, 1.7f, 121);
        const float b = strokes(u, v, {1, -1}, 10.f, 2.4f, 122);
        const int darkCount = a < 0.048f ? 2 : a < 0.318f ? 3 : 4;
        const int lightCount = b < 0.025f ? 5 : b < 0.14f ? 6 : b < 0.39f ? 7 : b < 0.69f ? 8 : 9;
        coal = clamp01(coal * pressure * darkCount / 4);
        chalk = clamp01(chalk * pressure * lightCount / 9);
        const Px sheet = mix(grey(128.f / 255), e.background, chalk);
        win.c[i] = mix(sheet, e.foreground, coal);
    });
}

// Réticulation. Sur les aplats de la série 26, un point isolé modifie
// un carré de 3 × 3 avant le tracé des contours. À la densité maximale
// il reste quelques trous, environ un par groupe de 512 pixels.
void reticulationGrain(const Win& win, float density, std::vector<uint8_t>& levels, const uint8_t (&paper)[256])
{
    // Tons du papier entièrement couvert, par pas de seize niveaux.
    // Au-delà du gris 112 le blanc sature après les deux gains. Estimer
    // la fin de la courbe sur les aplats de densités intermédiaires.
    static constexpr int covered[] = {64, 84, 103, 121, 136, 151, 164, 175, 186, 196, 205, 214, 222, 230, 238, 246, 255};
    std::array<std::array<uint8_t, 10>, 256> tones{};
    for (size_t i = 0; i < tones.size(); ++i) {
        const int span = i < 240 ? 16 : 15, offset = static_cast<int>(i % 16);
        const int full = (covered[i / 16] * (span - offset) + covered[i / 16 + 1] * offset + span / 2) / span;
        for (int n = 0; n <= 9; ++n)
            tones[i][n] = static_cast<uint8_t>(((9 - n) * paper[i] + n * full + 4) / 9);
    }
    const float probability = density * (511.f / (50 * 512));
    const int stride = win.w + 2;
    std::vector<uint8_t> dots(static_cast<size_t>(stride) * (win.h + 2));
    parallelFor(static_cast<size_t>(win.h + 2), [&](size_t y) {
        for (int x = 0; x < stride; ++x)
            dots[y * stride + x] = hash01(win.x0 + x - 1, win.y0 + static_cast<int>(y) - 1, 0, 171) < probability;
    });
    parallelFor(static_cast<size_t>(win.h), [&](size_t y) {
        const auto* row = dots.data() + y * stride;
        for (int x = 0; x < win.w; ++x) {
            int n = 0;
            for (int dy = 0; dy < 3; ++dy) {
                const auto* p = row + dy * stride + x;
                n += p[0] + p[1] + p[2];
            }
            auto& v = levels[y * win.w + x];
            v = tones[v][n];
        }
    });
}

// Réticulation et Pastels augmentent deux fois le contraste de 20 %.
// Les deux passages arrondissent séparément, même sur un aplat.
int pigmentGain(int v, int black = 0) { return std::clamp((6 * v + 2) / 5 - black, 0, 255); }

std::vector<uint8_t> reticulationPass(const std::vector<uint8_t>& src, int w, int h, int gain)
{
    const int stride = w + 3;
    std::vector<uint8_t> result(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const auto sharpen = [&](size_t i) {
            const int d = 4 * src[i] - src[i - 1] - src[i + 1] - src[i - stride] - src[i + stride];
            const int v = src[i] + gain * d;
            return gain == 1 ? std::clamp(v, 0, 255) : pigmentGain(v);
        };
        int previous = 0;
        for (int x = 0; x <= w; ++x) {
            const size_t j = (y + 1) * stride + x + 1;
            const int column = sharpen(j) + sharpen(j + stride);
            if (x > 0) result[y * w + x - 1] = static_cast<uint8_t>((previous + column) / 4);
            previous = column;
        }
    });
    return result;
}

void reticulation(Win& win, const Effect& e)
{
    // Les traits isolés jusqu'à quatre pixels disparaissent avant que
    // les niveaux de noir et de blanc soient mesurés sur toute l'image.
    auto levels = squareRank(paddedPlane(win, 9, 0, sketchTone), win.w, win.h, 9, 40);
    const auto ramp = toneRamp(levels, [](uint8_t v) { return v; }, e.get("foregroundLevel"), e.get("backgroundLevel"));
    for (auto& v : levels) v = ramp[v];

    // Les 256 gris de la série 15 donnent ces tons avant les deux gains.
    // Les paliers et les deux légers retours en arrière sont reproductibles.
    static constexpr uint8_t paper[256] = {
          0,   0,   1,   2,   2,   3,   4,   5,   5,   6,   7,   7,   8,   9,   9,  10,
         11,  11,  12,  13,  13,  14,  15,  15,  16,  16,  17,  18,  18,  19,  19,  20,
         20,  21,  22,  22,  23,  23,  25,  25,  26,  26,  27,  27,  28,  28,  29,  29,
         30,  30,  31,  32,  32,  33,  33,  34,  34,  35,  35,  35,  37,  37,  38,  38,
         38,  39,  39,  40,  41,  41,  41,  42,  42,  42,  44,  44,  44,  45,  45,  45,
         47,  47,  47,  47,  48,  49,  49,  49,  50,  50,  51,  51,  52,  52,  53,  53,
         53,  53,  54,  55,  55,  55,  56,  56,  57,  58,  58,  58,  59,  59,  59,  60,
         60,  60,  61,  61,  62,  62,  63,  63,  64,  64,  64,  65,  65,  65,  66,  66,
         67,  67,  68,  68,  69,  69,  69,  70,  70,  71,  71,  71,  72,  72,  72,  73,
         73,  73,  74,  74,  75,  75,  75,  76,  76,  77,  77,  77,  78,  78,  79,  79,
         80,  80,  80,  81,  81,  82,  82,  82,  83,  83,  84,  84,  85,  85,  85,  86,
         86,  87,  87,  87,  88,  89,  89,  89,  90,  90,  91,  91,  92,  92,  92,  93,
         94,  93,  94,  94,  95,  96,  96,  96,  97,  97,  98,  98,  99,  99, 100, 100,
        101, 101, 102, 102, 103, 103, 104, 104, 105, 105, 106, 106, 107, 107, 107, 108,
        109, 109, 110, 110, 111, 111, 112, 112, 113, 113, 114, 114, 115, 116, 116, 116,
        118, 118, 119, 118, 120, 120, 121, 121, 122, 122, 123, 123, 125, 125, 126, 128,
    };
    const float density = e.get("density");
    if (density > 0) reticulationGrain(win, density, levels, paper);
    else for (auto& v : levels) v = paper[v];

    // Les deux moyennes paires relisent chacune un voisin à gauche et
    // en haut. La seconde valeur la plus claire sur neuf élargit l'encre.
    const int w = win.w + 6, h = win.h + 6, stride = w + 2;
    std::vector<uint8_t> source(static_cast<size_t>(stride) * (h + 2));
    parallelFor(static_cast<size_t>(h + 2), [&](size_t y) {
        const auto* row = levels.data() + static_cast<size_t>(std::clamp(static_cast<int>(y) - 5, 0, win.h - 1)) * win.w;
        for (int x = 0; x < stride; ++x) source[y * stride + x] = row[std::clamp(x - 5, 0, win.w - 1)];
    });
    auto ink = squareRank(source, w, h, 3, 7);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const int v = source[(y + 1) * stride + x + 1], peak = ink[y * w + x];
            // Le ton le plus clair contribue moins près du blanc.
            const int weight = 191 - (3 * peak + 3) / 4;
            const int deposit = (v * (255 - weight) + peak * weight) / 255;
            ink[y * w + x] = static_cast<uint8_t>(pigmentGain(deposit));
        }
    });
    const auto first = reticulationPass(ink, win.w + 3, win.h + 3, 1);
    const auto result = reticulationPass(first, win.w, win.h, 2);
    each(win, [&](size_t i, int, int) { win.c[i] = galleryMix(e.foreground, e.background, result[i]); });
}

// Régler la valeur en conservant la teinte et la saturation du pixel.
Px withValue(const Px& p, float tone)
{
    const float value = std::max({p[0], p[1], p[2]});
    return value > 0 ? map(p, [=](float v) { return v / value * tone; }) : grey(tone);
}

// Contour postérisé arrondit la valeur TSV par pas de 128 à 2 niveaux,
// puis soustrait le tracé. L'intensité est le pourcentage de contours
// les plus marqués qui recevront la quantité maximale d'encre.
void posterEdges(Win& win, const Effect& e)
{
    const int side = 5 + toInt(std::round(e.get("edgeThickness")));
    const int step = 128 >> toInt(std::round(e.get("posterization")));
    const int w = win.w + 2, h = win.h + 2;
    std::vector<float> base(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const size_t row = static_cast<size_t>(std::clamp(static_cast<int>(y) - 1, 0, win.h - 1));
        const auto* src = win.c.data() + row * win.w;
        auto* dst = base.data() + y * w;
        for (int x = 0; x < win.w; ++x) dst[x + 1] = static_cast<float>(strokeValue(src[x]));
        dst[0] = dst[1];
        dst[w - 1] = dst[w - 2];
    });
    squareAverage(base, w, h, 3, 1);
    auto edges = base;
    squareAverage(edges, w, h, side, 1);
    std::array<size_t, 256> counts{};
    for (int y = 1; y <= win.h; ++y)
        for (int x = 1; x <= win.w; ++x) {
            const size_t j = static_cast<size_t>(y) * w + x;
            edges[j] = std::max(0.f, edges[j] - base[j]);
            ++counts[static_cast<size_t>(edges[j])];
        }
    size_t rank = static_cast<size_t>(static_cast<double>(win.c.size() - 1) * e.get("edgeIntensity") / 100);
    int peak = 255;
    while (peak > 1 && rank >= counts[peak]) rank -= counts[peak--];
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - win.y0 + 1) * w + (x - win.x0 + 1);
        const int level = std::min(255, ((static_cast<int>(base[j]) + step / 2) / step) * step);
        const float tone = clamp01(static_cast<float>(level) / 255 - edges[j] / static_cast<float>(peak));
        win.c[i] = withValue(win.c[i], tone);
    });
}

// Le minimum sur 2 × 2 relit la ligne du haut et la colonne de gauche.
// Accentuer ces deux voisins sur la source prolongée avant de recadrer.
std::vector<uint8_t> frescoShade(const Win& win)
{
    const int stride = win.w + 3;
    const auto src = paddedPlane(win, 4, 0, strokeValue);
    std::vector<uint8_t> sharp(static_cast<size_t>(win.w + 1) * (win.h + 1));
    parallelFor(static_cast<size_t>(win.h + 1), [&](size_t y) {
        for (int x = 0; x <= win.w; ++x) {
            const size_t j = (y + 1) * stride + x + 1;
            const int d = 4 * src[j] - src[j - 1] - src[j + 1] - src[j - stride] - src[j + stride];
            sharp[y * (win.w + 1) + x] = static_cast<uint8_t>(std::clamp(src[j] + 3 * d, 0, 255));
        }
    });
    return squareRank(sharp, win.w, win.h, 2, 0);
}

void fresco(Win& win, const Effect& e)
{
    // Mesurer le contraste sur la seule partie visible. Prolonger ensuite
    // les tons corrigés pour le lissage et les deux fenêtres du pinceau.
    const auto shade = frescoShade(win);
    const auto levels = toneRamp(shade, [](uint8_t v) { return v; }, 20, 20);
    constexpr int pad = 7; // diamètre maximal de 15 pixels
    const int w = win.w + 2 * pad, h = win.h + 2 * pad;
    std::vector<float> blurred(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const auto* row = shade.data() + static_cast<size_t>(std::clamp(static_cast<int>(y) - pad, 0, win.h - 1)) * win.w;
        for (int x = 0; x < w; ++x) blurred[y * w + x] = levels[row[std::clamp(x - pad, 0, win.w - 1)]];
    });
    squareAverage(blurred, w, h, 5, 1);
    const auto read = [&](int side, int) {
        const int stride = win.w + side - 1, rows = win.h + side - 1;
        const int offset = pad - side / 2;
        std::vector<uint8_t> plane(static_cast<size_t>(stride) * rows);
        parallelFor(static_cast<size_t>(rows), [&](size_t y) {
            const auto* row = blurred.data() + (y + offset) * w + offset;
            for (int x = 0; x < stride; ++x) plane[y * stride + x] = static_cast<uint8_t>(row[x]);
        });
        return plane;
    };
    brushPigment(e, win.w, win.h, 1, read, [&](size_t i, int, uint8_t v) { win.c[i] = galleryTint(win.c[i], v); });
}

void watercolor(Win& win, const Effect& e)
{
    const int w = win.w + 4, h = win.h + 4;
    std::vector<uint8_t> value(static_cast<size_t>(w) * h);
    colorPigment(win, e, 2, [&](size_t i, size_t c, uint8_t v) {
        value[i] = std::max(value[i], v);
        const size_t x = i % w, y = i / w;
        if (x >= 2 && x < static_cast<size_t>(w - 2) && y >= 2 && y < static_cast<size_t>(h - 2))
            win.c[(y - 2) * win.w + x - 2][c] = static_cast<float>(v) / 255;
    });
    // Doubler l'écart de valeur sur neuf voisins, puis ne garder que
    // le deuxième ton le plus clair pour éliminer les reflets isolés.
    std::vector<uint8_t> shade(static_cast<size_t>(w - 2) * (h - 2));
    parallelFor(static_cast<size_t>(h - 2), [&](size_t y) {
        for (int x = 0; x < w - 2; ++x) {
            int low = 255, high = 0;
            for (int dy = 0; dy < 3; ++dy)
                for (int dx = 0; dx < 3; ++dx) {
                    const int v = value[(y + dy) * w + x + dx];
                    low = std::min(low, v);
                    high = std::max(high, v);
                }
            const int v = value[(y + 1) * w + x + 1] - 2 * (high - low);
            shade[y * (w - 2) + x] = static_cast<uint8_t>(std::max(0, v));
        }
    });
    const auto tone = squareRank(shade, win.w, win.h, 3, 7);
    const auto levels = toneRamp(tone, [](uint8_t v) { return v; }, 8 * e.get("shadowIntensity"), 1);
    each(win, [&](size_t i, int, int) { win.c[i] = galleryTint(win.c[i], levels[tone[i]]); });
}

// Sur les mires de la galerie, Fresque et Aquarelle déposent davantage
// de pigment dans les détails serrés. Une marche isolée garde ses aplats.
// La fenêtre la plus uniforme autour du pixel limite le dépôt sur son bord.
void paintStrokes(Win& win, const Effect& e)
{
    const bool fresco = e.filter == Fresco;
    const float detail = e.get("brushDetail"), texture = e.get("texture") - 1;
    const float size = fresco ? e.get("brushSize") : 0;
    const float strength = 4 + (10 - detail) / 4 + texture / 2;
    const size_t count = win.c.size();
    std::vector<float> tone(count), changes(count), deviation(fresco ? 0 : count);
    for (size_t i = 0; i < count; ++i) tone[i] = static_cast<float>(strokeValue(win.c[i]));
    const auto offset = [&](int x, int y) {
        const int col = std::clamp(x - win.x0, 0, win.w - 1);
        const int row = std::clamp(y - win.y0, 0, win.h - 1);
        return static_cast<size_t>(row) * win.w + col;
    };
    each(win, [&](size_t i, int x, int y) {
        const auto diff = [&](int dx, int dy) { return std::abs(tone[i] - tone[offset(x + dx, y + dy)]); };
        changes[i] = (diff(-1, 0) + diff(1, 0) + diff(0, -1) + diff(0, 1)) / 2;
        if (fresco) return;
        float sum = 0, squares = 0;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const float v = tone[offset(x + dx, y + dy)];
                sum += v;
                squares += v * v;
            }
        deviation[i] = std::sqrt(std::max(0.f, 9 * squares - sum * sum)) / 9;
    });
    boxBlurN(changes, win.w, win.h, 1, 1 + toSize(size / 4));
    each(win, [&](size_t i, int x, int y) {
        float variation = changes[i], sigma = 255;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const size_t j = offset(x + dx, y + dy);
                variation = std::min(variation, changes[j]);
                if (!fresco) sigma = std::min(sigma, deviation[j]);
            }
        const float pigment = fresco
            ? strength * std::lerp(variation, changes[i], 0.2f + size / 40)
            : std::min((8 - detail * 0.35f) * sigma, (1.6f + detail / 40) * variation + 4) * (1 + texture / 5);
        tone[i] = std::max(0.f, std::floor(tone[i] - pigment)) / 255;
    });
    // Les gradins de Fresque donnent deux seuils fixes. Aquarelle ne
    // déplace que le noir, de huit centiles par cran d'intensité.
    if (fresco) strokeLevels(tone, 19, 19);
    else strokeLevels(tone, 8 * e.get("shadowIntensity"), 0);
    each(win, [&](size_t i, int, int) { win.c[i] = withValue(win.c[i], tone[i]); });
}

// L'écart entre le blanc et le noir locaux détermine le sens du trait.
// Mesurer aussi la couronne extérieure pour le lissage, puis prolonger
// le masque terminé jusqu'aux voisins que l'accentuation va relire.
std::vector<uint8_t> inkDirection(const Win& win)
{
    const int w = win.w + 2, h = win.h + 2;
    const auto src = paddedPlane(win, 3, 1, sketchTone);
    std::vector<uint8_t> range(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            int low = 255, high = 0;
            for (int j = 0; j < 3; ++j) {
                const auto* row = src.data() + (y + j) * (w + 2) + x;
                for (int k = 0; k < 3; ++k) {
                    low = std::min<int>(low, row[k]);
                    high = std::max<int>(high, row[k]);
                }
            }
            range[y * w + x] = static_cast<uint8_t>(high - low);
        }
    });
    std::vector<uint8_t> mask(win.c.size());
    each(win, [&](size_t i, int x, int y) {
        int sum = 0;
        for (int j = 0; j < 3; ++j) {
            const auto* row = range.data() + static_cast<size_t>(y - win.y0 + j) * w + (x - win.x0);
            sum += row[0] + row[1] + row[2];
        }
        mask[i] = static_cast<uint8_t>(sum / 9);
    });
    const auto weights = toneRamp(mask, [](uint8_t p) { return p; }, 40, 10);
    for (auto& m : mask) m = weights[m];
    return mask;
}

void inkOutlines(Win& win, const Effect& e)
{
    const int length = toInt(std::round(e.get("strokeLength")));
    const auto mask = inkDirection(win);
    directionalStrokes<true>(win, length, 4, [&](int x, int y) {
        return mask[static_cast<size_t>(std::clamp(y - 1, 0, win.h - 1)) * win.w + std::clamp(x - 1, 0, win.w - 1)];
    });
    const auto levels = toneRamp(win.c, strokeValue, e.get("darkIntensity"), e.get("lightIntensity"));
    each(win, [&](size_t i, int, int) { win.c[i] = galleryTint(win.c[i], levels[strokeValue(win.c[i])]); });
}

void darkStrokes(Win& win, const Effect& e)
{
    const float threshold = e.get("balance") / 10;
    auto strokes = diagonalRank<Px>(win, 15, 15, -1);
    each(win, [&](size_t i, int x, int y) {
        Px dark = win.c[i], weights{};
        for (int d : {-2, -1, 1, 2}) {
            const auto sample = win.at(x + d, y + d);
            for (size_t c = 0; c < 3; ++c) dark[c] = std::min(dark[c], sample[c]);
        }
        // La balance croise les deux directions sur trois pixels.
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const auto p = win.at(x + dx, y + dy);
                for (size_t c = 0; c < 3; ++c)
                    if (p[c] <= threshold) weights[c] += 1.f / 9;
            }
        for (size_t c = 0; c < 3; ++c) {
            auto& v = strokes[i][c];
            v = std::lerp(v, dark[c], weights[c]);
        }
    });
    win.c.swap(strokes);
    strokeLevels(win.c, 5 * e.get("blackIntensity"), 5 * e.get("whiteIntensity"));
}

// Le retour du pinceau suit la diagonale descendante sur trois lignes
// et deux colonnes. Il retient le deuxième ton le plus sombre des six.
int sumiReturn(const float* center, int stride)
{
    float first = 255, second = 255;
    for (int j = -1; j <= 1; ++j) {
        const float* p = center + j * (stride + 1);
        for (int k = -1; k <= 0; ++k) {
            second = std::min(second, std::max(first, p[k]));
            first = std::min(first, p[k]);
        }
    }
    return toInt(second);
}

// Les marches de gris montrent deux changements de pente, à 5 et 7.
int strokeGain(int pressure)
{
    return std::max({5 * pressure, 10 * pressure - 25, 20 * pressure - 95});
}

void sumiE(Win& win, const Effect& e)
{
    const int width = toInt(std::round(e.get("strokeWidth")));
    const int gain = strokeGain(toInt(std::round(e.get("strokePressure"))));
    const float contrast = e.get("contrast");
    // Le retour lit deux pixels à gauche, après un lissage de rayon un.
    constexpr int pad = 3;
    const int w = win.w + 2 * pad, h = win.h + 2 * pad;
    std::vector<float> ink(static_cast<size_t>(w) * h);
    {
        const auto tone = diagonalRank<uint8_t>(win, 15, 14, -1);
        const auto levels = toneRamp(tone, [](uint8_t v) { return v; }, contrast, 1.5f * contrast);
        const auto paddedTones = [&](auto visit) {
            parallelFor(static_cast<size_t>(h), [&](size_t y) {
                const auto* row = tone.data() + static_cast<size_t>(std::clamp(static_cast<int>(y) - pad, 0, win.h - 1)) * win.w;
                for (int x = 0; x < w; ++x)
                    visit(y * w + x, row[std::clamp(x - pad, 0, win.w - 1)]);
            });
        };
        paddedTones([&](size_t i, uint8_t v) { ink[i] = levels[v]; });
        squareAverage(ink, w, h, 3, 1);
        if (gain > 0) {
            // Le dépôt entre les deux lissages dépend du trait avant
            // contraste. La largeur règle le voisinage utilisé pour le mesurer.
            std::vector<float> paper(ink.size());
            paddedTones([&](size_t i, uint8_t v) { paper[i] = v; });
            squareAverage(paper, w, h, width, 1);
            paddedTones([&](size_t i, uint8_t v) {
                ink[i] = std::max(0.f, ink[i] - static_cast<float>(gain) * std::max(0.f, paper[i] - v));
            });
        }
    }
    squareAverage(ink, w, h, 3, 1);
    averageColors(win, win, 15);
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - win.y0 + pad) * w + (x - win.x0 + pad);
        win.c[i] = galleryTint(win.c[i], sumiReturn(ink.data() + j, w));
    });
}

// Reliefs procéduraux de la galerie. À 100 %, les mires montrent une
// répétition de 128 × 120 pixels. La toile compte environ 39 fils de
// chaîne et 41 fils de trame, avec une légère ondulation du tissage.
struct GalleryRelief {
    static constexpr int width = 128, height = 120;
    int w = 0, h = 0;
    std::vector<float> light;

    static float surface(const std::string& kind, int x, int y)
    {
        const float u = (2 * kPi / width) * static_cast<float>(x);
        const float v = (2 * kPi / height) * static_cast<float>(y);
        if (kind == "canvas") {
            const float weft = 41 * v + 0.5f;
            const float warp = 39 * u + 2 * v - std::cos(v);
            const float a = std::sin(weft) - 0.9f * std::sin(weft + u)
                            + 0.4f * (std::sin(weft - u - 1) - std::sin(weft + 2 * u));
            const float b = std::sin(warp) - 0.5f * (std::sin(warp + u) + std::sin(39 * u))
                            + 0.35f * std::sin(warp - u);
            const float twist = std::sin(warp - 3 * u + 2 * std::sin(5 * v)) * std::sin(weft + 2 * std::cos(4 * u));
            const float fibre = std::sin(28 * v + 2 * std::sin(12 * u + v)) + std::sin(30 * u + 1.6f * std::cos(14 * v + u));
            return 1.15f * a - 1.25f * b + 1.1f * twist + 0.5f * fibre + 4.6f * hash01(x, y, 0, 114);
        }
        if (kind == "brick") {
            const int row = y / 10;
            const int dx = (x + 16 * ((row + 1) % 2)) % 32, dy = y % 10;
            const int edge = std::min({dx, 31 - dx, dy, 9 - dy});
            // Un joint peu profond et deux grains de tailles différentes.
            float grain = 0;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i)
                    grain += hash01((x + width + i) % width, (y + height + j) % height, 0, 117);
            return std::min(4.8f, 4.35f * edge) + 3.2f * hash01(x, y, 0, 115) + (4.8f / 9) * grain;
        }
        if (kind == "burlap") {
            const float warp = 1.35f * std::sin(19 * u) + 0.75f * std::sin(23 * u + 2 * std::sin(7 * v + u))
                               + 0.9f * std::sin(29 * u + 2.3f * std::sin(4 * v + 3 * u));
            const float weft = 1.15f * (std::sin(17 * v + 0.8f) - std::sin(16 * v))
                               + 0.85f * std::sin(20 * v + 2 * std::sin(8 * u - 2 * v))
                               + 0.5f * std::sin(26 * v + 1.7f * std::sin(6 * u));
            const float crossing = std::cos(19 * u + 0.6f * std::sin(3 * v)) * std::cos(17 * v + 0.5f * std::sin(u));
            return warp + weft + 1.4f * crossing + 5.5f * hash01(x, y, 0, 117);
        }
        return 6.35f * hash01(x, y, 0, 116);
    }

    // Le motif de base ne dépend ni de la tuile du document ni de
    // l’éclairage. Ne calculer les fils qu’une fois par matière.
    static const std::vector<float>& pattern(const std::string& kind)
    {
        struct Tile {
            std::once_flag ready;
            std::vector<float> heights;
        };
        static Tile canvas, brick, burlap, sandstone;
        Tile& tile = kind == "canvas" ? canvas : kind == "brick" ? brick : kind == "burlap" ? burlap : sandstone;
        std::call_once(tile.ready, [&] {
            tile.heights.resize(width * height);
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) tile.heights[y * width + x] = surface(kind, x, y);
        });
        return tile.heights;
    }

    // Les quarante premiers niveaux sont linéaires. Au-delà, le
    // relief atteint progressivement dix fois la pente du niveau 40.
    static float intensity(float level)
    {
        if (level <= 40) return level;
        static constexpr float gains[] = {40, 50, 60, 70, 80, 100, 120, 160, 200, 300, 400};
        const int lo = std::min(49, toInt(level));
        return std::lerp(gains[lo - 40], gains[lo - 39], level - lo);
    }

    explicit GalleryRelief(const Effect& e)
    {
        const float relief = intensity(e.get("relief"));
        if (relief == 0) return;
        const std::string kind = e.choice("texture");
        const auto dir = lightDir(e.choice("light"));
        const Surface sheet(e, width, height);
        w = sheet.w;
        h = sheet.h;
        const auto scaled = sheet.make(e, 255, [&] { return pattern(kind); });
        const bool invert = e.flag("invert");
        const float gain = invert ? -relief : relief;
        const double perLevel = relief / 40.0;
        const auto sample = [&](int x, int y) { return scaled[((y + h) % h) * w + (x + w) % w]; };

        // Comparer les trois hauteurs tournées vers la lumière aux
        // trois hauteurs opposées. Sur une diagonale, le coin et ses
        // deux voisins ont le même poids.
        const int dx = -toInt(std::round(dir.first)), dy = -toInt(std::round(dir.second));
        const int a = std::clamp(dx + dy, -1, 1), b = std::clamp(dy - dx, -1, 1);
        light.resize(scaled.size());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (e.texture()) {
                    // Pour une carte de hauteurs, le relief s'applique
                    // séparément aux deux sommes, avant la soustraction.
                    const auto side = [&](int sign) {
                        const float sum = sample(x + sign * dx, y + sign * dy) + sample(x + sign * a, y + sign * b)
                                          + sample(x - sign * b, y + sign * a);
                        return static_cast<float>(std::round((invert ? 765 - sum : sum) * perLevel));
                    };
                    light[y * w + x] = side(1) - side(-1);
                } else {
                    const auto slope = [&](int i, int j) { return sample(x + i, y + j) - sample(x - i, y - j); };
                    light[y * w + x] = gain * (slope(dx, dy) + slope(a, b) + slope(-b, a));
                }
            }
    }

    float operator()(int x, int y) const
    {
        if (light.empty()) return 0;
        return light[((y % h + h) % h) * w + (x % w + w) % w];
    }
};

// Deux moyennes glissantes de même longueur donnent un trait diagonal
// plus chargé au centre. Calculer aussi la couronne nécessaire au relief
// des traits. Le prolongement intervient sur la source, avant les moyennes.
int pastelLength(const Effect& e) { return 9 + toInt(std::round(e.get("strokeLength"))); }

Win pastelStrokes(const Win& win, int length, SampleType depth)
{
    const int w = win.w + 2, h = win.h + 2;
    Win result{win.x0 - 1, win.y0 - 1, w, h, Pixels(static_cast<size_t>(w) * h, Px{})};
    // Deux passages de longueur paire déplacent le centre d'un pixel
    // vers le haut et la gauche. Prolonger la source après ce décalage.
    const int shift = length % 2 ? 0 : 1;
    const auto average = [=](float sum) {
        const float v = sum / static_cast<float>(length);
        return depth == SampleType::U8 ? std::floor(v) : v;
    };
    parallelFor(static_cast<size_t>(w + h - 1), [&](size_t line) {
        const int x = std::min(static_cast<int>(line), w - 1), y = static_cast<int>(line) - x;
        const int count = std::min(x + 1, h - y);
        const auto sample = [&](int j) {
            const auto p = win.at(result.x0 + x - j - shift, result.y0 + y + j - shift);
            return map(p, [depth](float v) { return depth == SampleType::U8 ? static_cast<float>(strokeByte(v)) : 255 * v; });
        };
        std::vector<Px> sums(static_cast<size_t>(length));
        Px first{}, second{};
        for (int j = 1 - length; j < 0; ++j) {
            const auto p = sample(j);
            for (size_t c = 0; c < 3; ++c) first[c] += p[c];
        }
        for (int j = 0; j < count + length - 1; ++j) {
            const auto enter = sample(j), leave = sample(j + 1 - length);
            auto& previous = sums[j % length];
            for (size_t c = 0; c < 3; ++c) {
                first[c] += enter[c];
                const float value = average(first[c]);
                second[c] += value - previous[c];
                previous[c] = value;
                first[c] -= leave[c];
            }
            const int pos = j + 1 - length;
            if (pos >= 0)
                result.c[static_cast<size_t>(y + pos) * w + (x - pos)] = map(second, average);
        }
    });
    return result;
}

void roughPastels(Win& win, const Effect& e, SampleType depth)
{
    const GalleryRelief relief(e);
    if (relief.light.empty()) return;
    const auto strokes = pastelStrokes(win, pastelLength(e), depth);
    const float detail = std::round(e.get("strokeDetail")) / 2;
    each(win, [&](size_t i, int x, int y) {
        const float amount = std::clamp(relief(x, y) * 3, 0.f, 255.f);
        if (amount == 0) return;
        const size_t j = static_cast<size_t>(y - strokes.y0) * strokes.w + (x - strokes.x0);
        for (size_t c = 0; c < 3; ++c) {
            // Le détail pondère chaque colonne avant la soustraction.
            const auto column = [&](size_t k) {
                const float v = detail * (strokes.c[k - strokes.w][c] + strokes.c[k][c] + strokes.c[k + strokes.w][c]);
                return depth == SampleType::U8 ? std::round(v) : v;
            };
            const float v = strokes.c[j][c] + column(j - 1) - column(j + 1);
            if (depth == SampleType::U8) {
                const int pigment = pigmentGain(pigmentGain(toInt(v)), 51);
                win.c[i][c] = galleryMixByte(strokeByte(win.c[i][c]), pigment, toInt(std::round(amount))) / 255.f;
            } else {
                const float pigment = clamp01((1.44f * v - 51) / 255);
                win.c[i][c] = std::lerp(win.c[i][c], pigment, amount / 255);
            }
        }
    });
}

int underpaintingBrush(const Effect& e) { return 9 + toInt(std::round(e.get("brushSize"))); }
int coverageSide(const Effect& e) { return 9 + toInt(std::round(e.get("textureCoverage"))); }

// Le pinceau dépose la valeur la plus fréquente. Sa différence avec la
// moyenne locale règle la part de toile visible, avant ajout du relief.
// La teinte dépend seulement de deux lissages de la source en couleur.
void underpainting(Win& win, const Effect& e)
{
    const int brush = underpaintingBrush(e), coverage = coverageSide(e);
    const int pad = coverage / 2, w = win.w + 2 * pad, h = win.h + 2 * pad;
    const auto paint = localMode(paddedPlane(win, brush, pad, strokeValue), w, h, brush);
    std::vector<float> mean(paint.begin(), paint.end());
    squareAverage(mean, w, h, coverage, 1);

    Win color{win.x0 - 4, win.y0 - 4, win.w + 8, win.h + 8, {}};
    color.c.resize(static_cast<size_t>(color.w) * color.h);
    averageColors(win, color, 9, 2);
    const GalleryRelief relief(e);
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - win.y0 + pad) * w + (x - win.x0 + pad);
        const int tone = toInt(mean[j]);
        const int amount = std::min(204, 8 * std::abs(tone - paint[j]));
        const int paper = std::clamp(tone + toInt(std::round(relief(x, y))), 0, 255);
        const int value = ((255 - amount) * paint[j] + amount * paper) / 255;
        win.c[i] = galleryTint(color.at(x, y), value);
    });
}

// En haute profondeur, conserver les nuances entre deux niveaux 8 bits.
void underpaintingFloat(Win& win, const Effect& e)
{
    const GalleryRelief relief(e);
    const int radius = coverageSide(e) / 2;
    const float brush = 4 + e.get("brushSize") / 2;
    const auto value = [](const Px& p) { return std::max({p[0], p[1], p[2]}); };
    auto base = win.c;
    boxRows(base.data()->data(), win.w, win.h, 3, 7);
    boxCols(base.data()->data(), win.w, win.h, 3, 7);
    std::vector<float> moments(win.c.size() * 2);
    for (size_t i = 0; i < win.c.size(); ++i) {
        const float tone = static_cast<float>(strokeValue(win.c[i]));
        moments[i * 2] = tone;
        moments[i * 2 + 1] = tone * tone;
    }
    boxBlurN(moments, win.w, win.h, 2, static_cast<size_t>(radius));
    each(win, [&](size_t i, int x, int y) {
        const float mean = moments[i * 2];
        const float sigma = std::sqrt(std::max(0.f, moments[i * 2 + 1] - mean * mean));
        const float coverage = 0.8f * clamp01(sigma / 34);
        const float paper = clamp01((mean + relief(x, y)) / 255);
        const auto tone = [&](int dx, int dy) { return value(win.at(x + dx, y + dy)); };
        const float slope = (tone(1, 0) - tone(-1, 0) + tone(0, 1) - tone(0, -1)) / 2;
        const float drift = std::clamp(slope, -2.f / 255, 2.f / 255) * brush * clamp01(1 - sigma / 23);
        const float paint = clamp01(value(win.c[i]) - drift);
        base[i] = withValue(base[i], std::lerp(paint, paper, coverage));
    });
    win.c.swap(base);
}

void galleryTexture(Win& win, const Effect& e)
{
    const GalleryRelief relief(e);
    if (relief.light.empty()) return;
    each(win, [&](size_t i, int x, int y) {
        const float bias = relief(x, y) / 255;
        win.c[i] = map(win.c[i], [bias](float v) { return clamp01(v + bias); });
    });
}

void conteCrayon(Win& win, const Effect& e)
{
    auto values = sketchGrey(win);
    squareAverage(values, win.w, win.h, 5, 1);
    // Chaque pigment a son propre seuil. Le relief intervient avant
    // le réglage de niveau et son arrondi, y compris dans les tons clairs.
    const int fg = 19 - toInt(std::round(e.get("foregroundLevel")));
    const int bg = 19 - toInt(std::round(e.get("backgroundLevel")));
    const GalleryRelief relief(e);
    each(win, [&](size_t i, int x, int y) {
        const int grain = toInt(std::round(relief(x, y)));
        const auto amount = [grain](int tone, int scale) {
            const int v = ((tone + grain) * scale + 2) / 4;
            return std::clamp(2 * (255 - v), 0, 255);
        };
        const int v = toInt(values[i]);
        const Px paper = galleryMix(grey(128.f / 255), e.background, amount(255 - v, bg));
        win.c[i] = galleryMix(paper, e.foreground, amount(v, fg));
    });
}

int reliefSide(const Effect& e) { return 16 - toInt(std::round(e.get("detail"))); }

int reliefMargin(const Effect& e)
{
    return 2 * (reliefSide(e) / 2 + toInt(std::round(e.get("smoothness"))) / 2) + 1;
}

// La lumière est projetée séparément sur les deux axes. Une pente
// déplace le reflet, un aplat garde sa position dans le document.
// Le lissage intervient après l'arrondi de chaque coordonnée.
struct ReliefSurface {
    Win& win;
    const Rect& bounds;
    int margin, smooth, w, h;
    Plane height;

    ReliefSurface(Win& src, const Rect& box, int pad, int side, Plane grey, int detail)
        : win(src), bounds(box), margin(pad), smooth(side), w(src.w + 2 * pad), h(src.h + 2 * pad), height(std::move(grey))
    {
        squareAverage(height, w, h, detail, 2);
    }

    ReliefSurface(Win& src, const Rect& box, const Effect& e)
        : ReliefSurface(src, box, reliefMargin(e), toInt(std::round(e.get("smoothness"))),
                        sketchGrey(src, reliefMargin(e)), reliefSide(e)) {}

    size_t index(int x, int y) const
    {
        return static_cast<size_t>(y - win.y0 + margin) * w + (x - win.x0 + margin);
    }

    Plane project(bool vertical, int length) const
    {
        const int origin = vertical ? win.y0 - bounds.y : win.x0 - bounds.x;
        std::array<float, 511> tilt{};
        for (int d = -255; d <= 255; ++d) {
            const int pos = static_cast<int>(std::round(length * (0.5 + std::atan(static_cast<double>(d)) / kPi)));
            // Une pente très raide peut arrondir la position à l'extrémité
            // du tour. Le reflet repart alors au début de l'axe.
            tilt[255 + d] = static_cast<float>(pos == length ? 0 : pos);
        }
        Plane axis(height.size());
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            for (int x = 0; x < w; ++x) {
                const size_t i = y * w + x;
                const int pos = vertical ? static_cast<int>(y) : x;
                const size_t prev = pos == 0 ? i : i - (vertical ? w : 1);
                const int slope = toInt(height[i] - height[prev]);
                axis[i] = slope == 0 ? static_cast<float>(std::max(0, origin + pos - margin)) : tilt[255 + slope];
            }
        });
        squareAverage(axis, w, h, smooth, 2);
        return axis;
    }

    // Sur une diagonale, la contribution de chaque axe dépend de sa
    // longueur. Les deux reliefs utilisent au moins 255 intervalles.
    template<class Tone> void illuminate(const Effect& e, Tone tone) const
    {
        int span = 0;
        std::vector<int> light(win.c.size());
        const auto add = [&](bool vertical, float direction) {
            if (direction == 0) return;
            const int length = std::max(255, (vertical ? bounds.h : bounds.w) - 1);
            span += length;
            const auto axis = project(vertical, length);
            each(win, [&](size_t i, int x, int y) {
                const int pos = toInt(axis[index(x, y)]);
                light[i] += direction < 0 ? length - pos : pos;
            });
        };
        const auto [dx, dy] = lightDir(e.choice("light"));
        add(false, dx);
        add(true, dy);
        const InkRamp ramp(e);
        each(win, [&](size_t i, int x, int y) {
            const int level = std::clamp(static_cast<int>(255LL * light[i] / span), 0, 255);
            win.c[i] = ramp[tone(level, index(x, y))];
        });
    }
};

// Pour Chrome, le relief est aussi l'image réfléchie. Prolonger la
// surface déjà lissée donne une pente nulle juste au bord du document.
void chrome(Win& win, const Effect& e, SampleType sample)
{
    const int side = 15 - toInt(std::round(e.get("detail")));
    const int smooth = 5 + toInt(std::round(e.get("smoothness")));
    const int pad = 2 * (std::max(side, smooth) / 2) + 1;
    const Rect box{win.x0, win.y0, win.w, win.h};
    ReliefSurface surface(win, box, pad, smooth, sketchGrey(win, pad), side);
    const int stride = surface.w;
    auto& field = surface.height;
    for (int y = pad; y < pad + win.h; ++y) {
        float* row = field.data() + static_cast<size_t>(y) * stride;
        std::fill_n(row, pad, row[pad]);
        std::fill_n(row + pad + win.w, pad, row[pad + win.w - 1]);
    }
    for (int y = 0; y < pad; ++y) {
        const auto copyRow = [&](int from, int to) {
            std::copy_n(field.data() + static_cast<size_t>(from) * stride, stride, field.data() + static_cast<size_t>(to) * stride);
        };
        copyRow(pad, y);
        copyRow(pad + win.h - 1, pad + win.h + y);
    }
    const auto horizontal = surface.project(false, win.w - 1);
    const auto vertical = surface.project(true, win.h - 1);
    if (sample != SampleType::U8) {
        // Les coordonnées suivent les mêmes pentes. Le gris réfléchi
        // conserve les nuances du document 16 ou 32 bits.
        field = sketchGrey(win, pad, sample);
        squareAverage(field, stride, surface.h, side, 2, sample);
    }
    each(win, [&](size_t i, int x, int y) {
        const size_t j = surface.index(x, y);
        const int u = std::clamp(toInt(horizontal[j]), 0, win.w - 1);
        const int v = std::clamp(toInt(vertical[j]), 0, win.h - 1);
        win.c[i] = grey(field[static_cast<size_t>(v + pad) * stride + u + pad] / 255);
    });
}

void plasticWrap(Win& win, const Effect& e, const Rect& bounds)
{
    const int strength = toInt(std::round(e.get("highlightStrength") * 255 / 20));
    if (strength == 0) return;
    const ReliefSurface surface(win, bounds, e);
    const auto horizontal = surface.project(false, bounds.w - 1);
    const auto vertical = surface.project(true, bounds.h - 1);
    const int radius = std::max(1, std::min(bounds.w, bounds.h) / 2);
    each(win, [&](size_t i, int x, int y) {
        const size_t j = surface.index(x, y);
        const int dx = std::abs(toInt(horizontal[j]) - bounds.w / 2);
        const int dy = std::abs(toInt(vertical[j]) - bounds.h / 2);
        const int distance = std::max(dx, dy) + (std::min(dx, dy) + 1) / 2;
        if (distance >= radius) return;
        // La luminosité, puis son opacité, sont quantifiées avant le mélange.
        const int light = 255 - static_cast<int>(255LL * distance / radius);
        const int alpha = strength * light / 255;
        win.c[i] = map(win.c[i], [&](float v) {
            return static_cast<float>((strokeByte(v) * (255 - alpha) + light * alpha) / 255) / 255;
        });
    });
}

void basRelief(Win& win, const Effect& e, const Rect& bounds)
{
    ReliefSurface(win, bounds, e).illuminate(e, [](int level, size_t) { return level; });
}

// Lissage du gris, dilatation sur 2 × 2, puis deux lissages de rayon un
// pour le contour. Le biseau ajoute deux lissages de rayon deux de chaque
// côté du calcul de pente. Le pixel précédent donne la pente.
constexpr int plasterMargin = 1 + 2 + 4 + 1 + 4;

Plane plasterMask(const Win& win, const Effect& e, int w, int h)
{
    const int size = toInt(std::round(e.get("smoothness")));
    const int threshold = std::min(254, toInt(e.get("imageBalance") * 255 / 50));
    Plane mask(static_cast<size_t>(w) * h);
    {
        auto tone = sketchGrey(win, plasterMargin);
        squareAverage(tone, w, h, size, 1);
        parallelFor(static_cast<size_t>(h), [&](size_t y) {
            const float* row = tone.data() + y * w;
            const float* prev = y == 0 ? row : row - w;
            for (int x = 0; x < w; ++x) {
                const int left = std::max(0, x - 1);
                const float peak = std::max({row[left], row[x], prev[left], prev[x]});
                mask[y * w + x] = peak >= static_cast<float>(threshold) ? 255.f : 0.f;
            }
        });
    }
    squareAverage(mask, w, h, 3, 2);
    return mask;
}

void plaster(Win& win, const Effect& e, const Rect& bounds)
{
    const int w = win.w + 2 * plasterMargin, h = win.h + 2 * plasterMargin;
    const auto mask = plasterMask(win, e, w, h);
    const ReliefSurface surface(win, bounds, plasterMargin, 5, mask, 5);
    surface.illuminate(e, [&](int level, size_t i) {
        const int opacity = toInt(mask[i]);
        return (level + 255 - opacity) * opacity / 255;
    });
}

// Sur la rampe de gris, la balance de Tampon avance par cinq niveaux,
// puis par deux entre 11 et 46. Le premier gris égal au seuil reste blanc.
int stampThreshold(int balance)
{
    if (balance <= 2) return std::max(0, 4 * balance - 3);
    if (balance <= 11) return 5 * balance - 5;
    if (balance <= 46) return 2 * balance + 28;
    if (balance <= 47) return 125;
    if (balance <= 48) return 150;
    return balance == 49 ? 200 : 255;
}

constexpr int stampRadius = 5, stampRankRadius = 2;

void stamp(Win& win, const Effect& e)
{
    const int threshold = stampThreshold(toInt(std::round(e.get("lightDarkBalance"))));
    if (threshold == 0) {
        std::fill(win.c.begin(), win.c.end(), e.background);
        return;
    }
    const int smooth = toInt(std::round(e.get("smoothness")));
    const int margin = 2 * (smooth / 2);
    const int w = win.w + 2 * margin, h = win.h + 2 * margin;
    Plane paper(static_cast<size_t>(w) * h);
    {
        const int stride = w + 2 * stampRankRadius, rows = h + 2 * stampRankRadius;
        std::vector<uint8_t> dark(static_cast<size_t>(stride) * rows);
        {
            // Les deux moyennes portent sur la source prolongée. Seule
            // une rupture vers un ton plus sombre ajoute de l'encre.
            constexpr int side = 2 * stampRadius + 1;
            const auto src = paddedPlane(win, side, margin + stampRankRadius, sketchTone);
            const int pitch = stride + 2 * stampRadius;
            const int lines = rows + 2 * stampRadius;
            Plane wide(src.size());
            parallelFor(static_cast<size_t>(lines), [&](size_t y) { std::copy_n(src.data() + y * pitch, pitch, wide.data() + y * pitch); });
            squareAverage(wide, pitch, lines, side, 2);
            parallelFor(static_cast<size_t>(rows), [&](size_t y) {
                for (int x = 0; x < stride; ++x) {
                    const size_t j = (y + stampRadius) * pitch + x + stampRadius;
                    const int value = toInt(wide[j]);
                    const int ink = 8 * std::max(0, value - src[j]);
                    dark[y * stride + x] = std::max(0, value - ink) < threshold;
                }
            });
        }
        // Un point isolé disparaît. Il faut cinq pixels sombres dans
        // le carré de 5 × 5 pour que le trait atteigne le centre.
        constexpr int kRows = 32;
        parallelFor(static_cast<size_t>((h + kRows - 1) / kRows), [&](size_t k) {
            const int start = static_cast<int>(k) * kRows, end = std::min(start + kRows, h);
            slideSums(stride, rows, 2 * stampRankRadius + 1, start + stampRankRadius, end + stampRankRadius,
                      [&](int y) { return dark.data() + static_cast<size_t>(y) * stride; },
                      [&](int y, const int* sums) {
                          float* const out = paper.data() + static_cast<size_t>(y - stampRankRadius) * w;
                          for (int x = 0; x < w; ++x) out[x] = sums[x + stampRankRadius] > 4 ? 0.f : 255.f;
                      });
        });
    }
    squareAverage(paper, w, h, smooth, 2);
    const InkRamp ramp(e);
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - win.y0 + margin) * w + (x - win.x0 + margin);
        win.c[i] = ramp[std::clamp(24 * toInt(paper[j]) - 7 * 255, 0, 255)];
    });
}

// L'accentuation en croix prend un pixel, le trait sur quinze lignes
// en prend huit à gauche, puis le lissage 3 × 3 en prend un de plus.
// Le premier trait de pression porte sur neuf lignes et trois colonnes.
constexpr int pencilMargin = 1 + 8 + 1;
constexpr int pressureMargin = 4 + 1;

int pencilWidth(const Effect& e)
{
    return toInt(std::round(e.get(e.filter == Charcoal ? "charcoalThickness" : "pencilWidth")));
}

Unzeroed<uint8_t> pencilPressure(const Win& win, int width, int margin, int gain)
{
    const int pad = margin + pressureMargin + width;
    const int w = win.w + 2 * pad, h = win.h + 2 * pad;
    auto tone = sketchGrey(win, pad);
    squareAverage(tone, w, h, 2 * width + 1, 1);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const auto* row = win.c.data() + static_cast<size_t>(std::clamp(static_cast<int>(y) - pad, 0, win.h - 1)) * win.w;
        for (int x = 0; x < w; ++x) {
            const int value = sketchTone(row[std::clamp(x - pad, 0, win.w - 1)]);
            float& v = tone[y * w + x];
            v = static_cast<float>(std::clamp((toInt(v) - value) * gain, 0, 255));
        }
    });
    // Le huitième dépôt le plus fort parmi 27 échantillons fixe la
    // pression. La colonne du milieu passe par le pixel courant.
    const int offset = pressureMargin + width;
    return diagonalRank<uint8_t>(win.w + 2 * margin, win.h + 2 * margin, 9, 19, -1, 3, [&](int x, int y) {
        return toInt(tone[static_cast<size_t>(y + offset) * w + (x + offset + 1)]);
    });
}

// Le fusain utilise le gris de la source. Pour le crayon de couleur,
// traiter un canal à la fois limite la mémoire des deux diagonales.
template <class T> std::vector<T> pencilMarks(const Win& win, const Unzeroed<uint8_t>& pressure, T paper, int channel)
{
    const bool charcoal = channel < 0;
    const int w = win.w + (charcoal ? 2 : 0), h = win.h + (charcoal ? 2 : 0);
    const int stride = w + 2 * pencilMargin, rows = h + 2 * pencilMargin;
    std::vector<T> pigment(pressure.size());
    const int pad = pencilMargin + (charcoal ? 1 : 0);
    parallelFor(static_cast<size_t>(rows), [&](size_t y) {
        const auto* row = win.c.data() + static_cast<size_t>(std::clamp(static_cast<int>(y) - pad, 0, win.h - 1)) * win.w;
        for (int x = 0; x < stride; ++x) {
            const auto& p = row[std::clamp(x - pad, 0, win.w - 1)];
            const size_t i = y * stride + x;
            if constexpr (std::is_same_v<T, float>) {
                const float source = charcoal ? 85 * (p[0] + p[1] + p[2]) : 255 * p[channel];
                pigment[i] = std::lerp(paper, std::isfinite(source) ? source : 0.f, static_cast<float>(pressure[i]) / 255);
            } else {
                pigment[i] = galleryMixByte(paper, charcoal ? sketchTone(p) : strokeByte(p[channel]), pressure[i]);
            }
        }
    });
    // En 8 bits, le crayon arrondit la moyenne et le fusain la tronque.
    const int pitch = stride - 2;
    std::vector<T> smooth(static_cast<size_t>(pitch) * (rows - 2));
    parallelFor(static_cast<size_t>(rows - 2), [&](size_t y) {
        const auto col = [&](int x) {
            const size_t i = y * stride + x;
            return pigment[i] + pigment[i + stride] + pigment[i + 2 * stride];
        };
        auto a = col(0), b = col(1);
        for (int x = 0; x < pitch; ++x) {
            const auto c = col(x + 2);
            if constexpr (std::is_same_v<T, float>) smooth[y * pitch + x] = (a + b + c) / 9;
            else smooth[y * pitch + x] = static_cast<uint8_t>((a + b + c + (charcoal ? 0 : 4)) / 9);
            a = b;
            b = c;
        }
    });
    const auto sample = [&](int x, int y) { return smooth[static_cast<size_t>(y + 8) * pitch + (x + 8)]; };
    const auto strokes = [&](int direction) {
        if constexpr (std::is_same_v<T, uint8_t>) {
            return diagonalRank<uint8_t>(w + 2, h + 2, 15, 15, direction, 2, sample);
        } else {
            // Le classement sur 256 cases perdrait les nuances d'un
            // document 16 ou 32 bits. Sélectionner le même rang en flottants.
            std::vector<float> out(static_cast<size_t>(w + 2) * (h + 2));
            parallelFor(static_cast<size_t>(h + 2), [&](size_t y) {
                std::array<float, 30> values;
                for (int x = 0; x < w + 2; ++x) {
                    auto next = values.begin();
                    for (int j = -7; j <= 7; ++j) {
                        *next++ = sample(x + direction * j, static_cast<int>(y) + j);
                        *next++ = sample(x + direction * j - 1, static_cast<int>(y) + j);
                    }
                    std::nth_element(values.begin(), values.begin() + 15, values.end());
                    out[y * (w + 2) + x] = values[15];
                }
            });
            return out;
        }
    };
    auto down = strokes(1);
    const auto up = strokes(-1);
    for (size_t i = 0; i < down.size(); ++i) down[i] = static_cast<T>((down[i] + up[i]) / 2);
    pigment.resize(static_cast<size_t>(w) * h);
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const size_t j = (y + 1) * (w + 2) + x + 1;
            const auto neighbors = down[j - 1] + down[j + 1] + down[j - (w + 2)] + down[j + (w + 2)];
            const auto v = 9 * down[j] - 2 * neighbors;
            pigment[y * w + x] = static_cast<T>(std::clamp<decltype(+v)>(v, 0, 255));
        }
    });
    return pigment;
}

template <class T> void coloredPencil(Win& win, const Effect& e)
{
    const int gain = strokeGain(toInt(std::round(e.get("strokePressure"))));
    const float brightness = e.get("paperBrightness") * 255 / 50;
    const T paper = static_cast<T>(std::is_same_v<T, float> ? brightness : std::round(brightness));
    if (gain == 0) {
        std::fill(win.c.begin(), win.c.end(), grey(static_cast<float>(paper) / 255));
        return;
    }
    const auto pressure = pencilPressure(win, pencilWidth(e), pencilMargin, gain);
    for (int c = 0; c < 3; ++c) {
        const auto marks = pencilMarks(win, pressure, paper, c);
        each(win, [&](size_t i, int, int) { win.c[i][c] = static_cast<float>(marks[i]) / 255; });
    }
}

template <class T> void charcoal(Win& win, const Effect& e)
{
    const auto pressure = pencilPressure(win, pencilWidth(e), pencilMargin + 1, strokeGain(8));
    auto marks = pencilMarks(win, pressure, T(128), -1);
    // La balance déplace le noir. Le détail élargit la plage de gris
    // jusqu'à la valeur du papier. Le lissage 2 × 2 vient en dernier.
    const int low = 50 + 73 * toInt(std::round(e.get("lightDarkBalance"))) / 100;
    constexpr int ranges[] = {5, 15, 25, 35, 50, 65};
    const int span = std::min(128 - low, ranges[toInt(std::round(e.get("detail")))]);
    for (auto& v : marks) {
        if constexpr (std::is_same_v<T, float>) v = clamp01((v - static_cast<float>(low)) / static_cast<float>(span));
        else v = static_cast<uint8_t>(std::clamp((v - low) * 255 / span, 0, 255));
    }
    const int w = win.w + 2;
    each(win, [&](size_t i, int x, int y) {
        const size_t j = static_cast<size_t>(y - win.y0 + 1) * w + (x - win.x0 + 1);
        const auto level = (marks[j] + marks[j - 1] + marks[j - w] + marks[j - w - 1]) / 4;
        if constexpr (std::is_same_v<T, float>) win.c[i] = mix(e.foreground, e.background, level);
        else win.c[i] = galleryMix(e.foreground, e.background, level);
    });
}

// Effet mosaïque. Le pas comprend le carreau et le joint. Deux échelles
// de déformation donnent les irrégularités du tracé et des arêtes. Les
// dimensions et la couverture sont estimées sur des aplats de la série 16.
void mosaicTiles(Win& win, const Effect& e, const Rect& bounds)
{
    const int size = toInt(std::round(e.get("tileSize")));
    const int width = toInt(std::round(e.get("groutWidth")));
    const int light = (255 * toInt(std::round(e.get("lightenGrout"))) + 5) / 10;
    const float pitch = static_cast<float>(size + width);
    const float sx = pitch * (1 + 7.5f * e.scale / std::max(bounds.w, 1));
    const float sy = pitch * (1 + 7.5f * e.scale / std::max(bounds.h, 1));
    const float half = std::min(pitch * 0.48f, 0.39f * e.scale + 0.61f * width);
    std::vector<uint8_t> height(win.c.size());
    each(win, [&](size_t i, int x, int y) {
        const float fx = static_cast<float>(x - bounds.x), fy = static_cast<float>(y - bounds.y);
        const auto edge = [&](float pos, float step, uint32_t seed) {
            const float wide = vnoise(fx / (14 * e.scale), fy / (14 * e.scale), seed) - 0.5f;
            const float fine = vnoise(fx / (5.5f * e.scale), fy / (5.5f * e.scale), seed + 2) - 0.5f;
            const float offset = pos + 3 * e.scale + 9.5f * e.scale * wide + 2.6f * e.scale * fine;
            return std::abs(remEuclid(offset + step / 2, step) - step / 2);
        };
        int v = strokeValue(win.c[i]);
        if (edge(fx, sx, 221) < half || edge(fy, sy, 222) < half) {
            // Le joint garde la teinte du pixel. Plus le pixel est clair,
            // plus il réagit au curseur. Les deux divisions tronquent.
            const int base = v * 2 / 5;
            v = base + (v - base) * (v * light / 255) / 255;
        }
        height[i] = static_cast<uint8_t>(v);
    });
    each(win, [&](size_t i, int x, int y) {
        const int shade = paperShade(win, x, y, 10, [&](size_t k) { return height[k]; });
        win.c[i] = galleryTint(win.c[i], height[i] + shade);
    });
}

int patchSize(const Effect& e) { return 5 + toInt(std::round(e.get("squareSize"))); }

// Patchwork. Chaque carré prend la couleur moyenne de sa surface. Les
// coutures restent alignées sur le document, même sur une tuile d'aperçu.
// Un pixel transparent ne compte pas dans la moyenne, un demi-transparent pour moitié (PhotoCraft #28851)
void patchwork(Win& win, const Effect& e, const Rect& bounds, const FloatImage& px)
{
    const int side = patchSize(e), blur = std::max(1, side / 3);
    const auto phase = [side](int offset) { return (offset % side + side) % side; };
    const int ox = phase(win.x0 - bounds.x), oy = phase(win.y0 - bounds.y);
    const int cols = (win.w + ox + side - 1) / side, rows = (win.h + oy + side - 1) / side;
    Plane height(win.c.size());
    parallelFor(static_cast<size_t>(rows), [&](size_t row) {
        const int y = static_cast<int>(row) * side - oy;
        const int top = std::max(y, 0), bottom = std::min(y + side, win.h);
        for (int col = 0; col < cols; ++col) {
            const int x = col * side - ox;
            const int left = std::max(x, 0), right = std::min(x + side, win.w);
            Px sum{}, plain{};
            float weight = 0;
            for (int j = top; j < bottom; ++j) {
                const size_t line = static_cast<size_t>(j) * win.w;
                for (int k = left; k < right; ++k) {
                    const float a = clamp01(px[(line + k) * 4 + 3]);
                    for (int c = 0; c < 3; ++c) {
                        const float v = clamp01(win.c[line + k][c]);
                        plain[c] += v;
                        sum[c] += v * a;
                    }
                    weight += a;
                }
            }
            const float area = weight > 0 ? weight : static_cast<float>((right - left) * (bottom - top));
            const Px color = map(weight > 0 ? sum : plain, [area](float v) { return v / area; });
            const float noise = hash01(win.x0 - bounds.x + x, win.y0 - bounds.y + y, 0, 231) - 0.5f;
            const float v = float(strokeValue(color));
            const float lift = blur == 1 ? 26.f : std::max(0.f, 8.f + 15.f / blur - v * 0.4f);
            const float level = std::round(v + (v + lift + noise * 70 / blur) * (1 - v / 255));
            for (int j = top; j < bottom; ++j) {
                const size_t start = static_cast<size_t>(j) * win.w;
                std::fill_n(win.c.data() + start + left, right - left, color);
                std::fill_n(height.data() + start + left, right - left, level);
            }
        }
    });
    // Profils de couture mesurés sur une feuille blanche. Les carrés
    // de 5 et 8 pixels se touchent sans creux. Les autres s'assombrissent
    // sur une à cinq colonnes, avec le même profil dans les deux axes.
    static constexpr int stitches[11][5] = {
        {}, {0, 0, 1}, {0, 0, 1}, {}, {1, 1}, {0, 1, 1}, {0, 1, 1},
        {0, 1, 3, 1}, {0, 1, 3, 1}, {0, 0, 1, 1}, {1, 3, 6, 3, 1}
    };
    float profile[15];
    for (int i = 0; i < side; ++i)
        profile[i] = i < 5 && side >= 5 ? 1.f - float(stitches[side - 5][i]) / (blur * blur) : 1.f;
    squareAverage(height, win.w, win.h, blur, 2);
    Plane channel(win.c.size());
    for (size_t c = 0; c < 3; ++c) {
        each(win, [&](size_t i, int, int) { channel[i] = float(strokeByte(win.c[i][c])); });
        squareAverage(channel, win.w, win.h, blur, 2);
        each(win, [&](size_t i, int, int) { win.c[i][c] = channel[i] / 255; });
    }
    each(win, [&](size_t i, int x, int y) {
        const float mask = profile[(x - win.x0 + ox) % side] * profile[(y - win.y0 + oy) % side];
        height[i] -= std::round((1 - mask) * strokeValue(win.c[i]));
    });
    const int gain = paperGain(e);
    each(win, [&](size_t i, int x, int y) {
        const int shade = paperShade(win, x, y, gain, [&](size_t k) { return toInt(height[k]); });
        win.c[i] = galleryTint(win.c[i], toInt(height[i]) + shade);
    });
}

// Vitrail. Le pas est mesuré sur fond blanc, sans éclairage. Les dix
// dernières tailles passent progressivement à de très grands morceaux.
float glassCell(const Effect& e)
{
    const int size = toInt(std::round(e.get("cellSize")));
    static constexpr int large[] = {90, 97, 117, 148, 178, 212, 286, 366, 550, 890};
    return static_cast<float>(size <= 40 ? 2 * (size + 1) : large[size - 41]);
}

void stainedGlass(Win& win, const Effect& e, const Rect& bounds)
{
    const float step = glassCell(e) * e.scale;
    const int w = std::max(bounds.w, 1), h = std::max(bounds.h, 1);
    const int rows = std::max(1, toInt(std::round(h / step)));
    const float sy = static_cast<float>(h) / rows;
    // Sur les grandes cellules, arrondir les deux dimensions séparément
    // change trop la surface des morceaux. Répartir le nombre de centres
    // estimé sur tout le document entre les rangées, à une unité près.
    const int columns = std::max(1, toInt(std::round(w / step)));
    const double perRow = std::max(1., (double(w) / step) * std::max(1., double(h) / step) / rows);
    const auto rowColumns = [&](int row) {
        // Si les deux axes tiennent dans une seule case, conserver un
        // morceau unique même quand son aire dépasse une case et demie.
        if (step <= 82 * e.scale || (rows == 1 && columns == 1)) return columns;
        return static_cast<int>(std::round((row + 1) * perRow) - std::round(row * perRow));
    };
    const int thickness = toInt(std::round(e.get("borderThickness")));
    // Largeur des joints relevée perpendiculairement à une arête, en pixels.
    const float width = (thickness == 1 ? 0.85f : thickness <= 6 ? 0.5f * thickness + 0.6f
                         : thickness <= 17 ? thickness - 2.4f : 2.f * thickness - 19.4f) * e.scale;
    const float radius = std::max(1.f, std::min(w, h) * 0.5f);
    const float light = e.get("lightIntensity") * 32.f;
    const Win src{win.x0, win.y0, win.w, win.h, win.c};
    each(win, [&](size_t i, int x, int y) {
        const float fx = static_cast<float>(x - bounds.x) + 0.5f, fy = static_cast<float>(y - bounds.y) + 0.5f;
        const int row = std::clamp(toInt(fy / sy), 0, rows - 1);
        // Une graine par case, légèrement décentrée. Les centres du verre
        // restent les mêmes dans une tuile et dans le document entier.
        struct Point { float x, y, d2; };
        std::array<Point, 9> points;
        int n = 0, nearest = 0;
        for (int v = std::max(0, row - 1); v <= std::min(row + 1, rows - 1); ++v) {
            const int cols = rowColumns(v);
            const float sx = static_cast<float>(w) / cols;
            const int col = std::clamp(toInt(fx / sx), 0, cols - 1);
            for (int u = std::max(0, col - 1); u <= std::min(col + 1, cols - 1); ++u) {
                const float px = (u + 0.19f + 0.62f * hash01(u, v, 11, 241)) * sx;
                const float py = (v + 0.19f + 0.62f * hash01(u, v, 12, 241)) * sy;
                const float d2 = (px - fx) * (px - fx) + (py - fy) * (py - fy);
                points[n] = {px, py, d2};
                if (d2 < points[nearest].d2) nearest = n;
                ++n;
            }
        }
        const auto& p = points[nearest];
        // La distance à la médiatrice donne une épaisseur constante, même
        // entre deux cellules très inégales. Le cadre suit le bord du document.
        float edge = std::min({fx, fy, w - fx, h - fy});
        for (int j = 0; j < n; ++j) {
            if (j == nearest) continue;
            const auto& q = points[j];
            const float dx = q.x - p.x, dy = q.y - p.y;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (distance > 0) edge = std::min(edge, (q.d2 - p.d2) / (2 * distance));
        }
        const float glass = clamp01(0.5f + (edge - width * 0.5f) * 0.8f);
        const Px color = src.at(bounds.x + toInt(p.x), bounds.y + toInt(p.y));
        const Px pixel = mix(e.foreground, color, glass);
        const float dx = fx - 0.5f - w / 2, dy = fy - 0.5f - h / 2;
        const float glow = light * glass * clamp01(1 - std::sqrt(dx * dx + dy * dy) / radius);
        const float value = clamp01((1.25f * strokeValue(pixel) - 32 + glow) / 255);
        win.c[i] = withValue(pixel, value);
    });
}

} // namespace

// ---------------------------------------------------------------- portée

std::vector<Effect> reduced(const std::vector<Effect>& effects, double scale)
{
    // Chaque longueur d'un effet est |valeur - from| : elle suit la réduction, sans tomber sous un pixel
    struct Length {
        int filter;
        const char* key;
        float from = 0;
        bool whole = false; // peut être nulle
    };
    static constexpr Length lengths[] = {
        {ColoredPencil, "pencilWidth"}, {Charcoal, "charcoalThickness"}, {DryBrush, "brushSize", -5}, {DryBrush, "brushDetail", 15},
        {NeonGlow, "glowSize", 0, true}, {PaintDaubs, "brushSize"}, {PaletteKnife, "strokeSize"}, {PlasticWrap, "detail", 16},
        {PlasticWrap, "smoothness"}, {PosterEdges, "edgeThickness", -5}, {RoughPastels, "strokeLength", -9}, {RoughPastels, "scaling"},
        {SmudgeStick, "strokeLength", 0, true}, {Sponge, "brushSize", -1}, {Sponge, "smoothness", -3}, {Underpainting, "brushSize", -9},
        {Underpainting, "textureCoverage", -9}, {Underpainting, "scaling"}, {AccentedEdges, "edgeWidth"}, {AccentedEdges, "smoothness"},
        {GlowingEdges, "edgeWidth"}, {GlowingEdges, "smoothness"}, {AngledStrokes, "strokeLength"}, {Crosshatch, "strokeLength"},
        {InkOutlines, "strokeLength"}, {Spatter, "sprayRadius", 0, true}, {Spatter, "smoothness", -1 / 0.35f}, {SprayedStrokes, "strokeLength", 0, true},
        {SprayedStrokes, "sprayRadius", 0, true}, {SumiE, "strokeWidth"}, {Glass, "smoothness"}, {Glass, "scaling"}, {OceanRipple, "rippleSize"},
        {OceanRipple, "rippleMagnitude", 0, true}, {BasRelief, "detail", 16}, {BasRelief, "smoothness"}, {Chrome, "detail", 15},
        {Chrome, "smoothness", -5}, {ConteCrayon, "scaling"}, {GraphicPen, "strokeLength", 0, true}, {HalftonePattern, "size"},
        {Photocopy, "detail"}, {Plaster, "smoothness"}, {Stamp, "smoothness"}, {WaterPaper, "fiberLength"}, {Craquelure, "crackSpacing", 0, true},
        {MosaicTiles, "tileSize"}, {MosaicTiles, "groutWidth", 0, true}, {Patchwork, "squareSize", -5}, {Texturizer, "scaling"},
    };
    std::vector<Effect> out = effects;
    if (scale >= 1) return out;
    for (Effect& e : out) {
        for (const Length& l : lengths) {
            if (l.filter != e.filter) continue;
            const float length = e.get(l.key) - l.from, less = length * static_cast<float>(scale);
            e.values[l.key] = l.from + (l.whole || std::abs(less) >= 1 ? less : std::copysign(std::min(1.0f, std::abs(length)), length));
        }
        e.scale = static_cast<float>(scale);
    }
    return out;
}

double smallestScale(const std::vector<Effect>& effects)
{
    double smallest = 0.25;
    for (const Effect& e : effects) {
        if (!e.visible) continue;
        switch (e.filter) {
        // Seuil, relief, reflets ou coutures d'un pixel : une image réduite n'a plus les mêmes contours
        case Stamp:
        case BasRelief:
        case Chrome:
        case PlasticWrap:
        case Patchwork: return 1;
        case Plaster:
        case Charcoal:
        case SumiE:
        case Fresco:
        case Glass:
        case GlowingEdges:
        case PosterEdges: smallest = 0.5; break;
        default: break;
        }
    }
    return smallest;
}

// Jusqu'où Contour accentué et Contour lumineux portent un pixel dans un autre
static int edgesSpread(const Effect& e)
{
    return toInt(std::round(e.get("smoothness"))) / 2 + (toInt(std::round(e.get("edgeWidth"))) + 1) / 2;
}

int reach(const std::vector<Effect>& effects)
{
    long total = 0;
    for (const Effect& e : effects) {
        if (!e.visible) continue;
        const auto g = [&](const char* k) { return e.get(k); };
        int r = 0;
        switch (e.filter) {
        case ColoredPencil:
        case Charcoal: r = pencilWidth(e) + pressureMargin + pencilMargin + (e.filter == Charcoal ? 1 : 0); break;
        case Cutout: return 1 << 20; // toute l'image : les zones sont tracées sur l'ensemble
        case DryBrush: r = std::max(5 + toInt(std::round(g("brushSize"))), 15 - toInt(std::round(g("brushDetail")))) / 2; break;
        case FilmGrain: r = g("intensity") >= 0.5f ? 1 << 20 : 0; break;
        case DiffuseGlow: r = g("glowAmount") >= 0.5f && g("clearAmount") >= 0.5f ? 2 * diffuseRadius : 0; break;
        case Grain:
        case Texturizer:
        case Craquelure: r = 0; break;
        case RoughPastels:
            if (g("relief") > 0) r = pastelLength(e) | 1;
            break;
        case ConteCrayon: r = 2; break;
        case NeonGlow: {
            const int size = toInt(std::round(std::abs(g("glowSize"))));
            r = 2 * (size + neonRadius(size));
            break;
        }
        case PaintDaubs: {
            const int radius = toInt(std::round(g("brushSize"))) / 2;
            const auto brush = e.choice("brushType");
            r = brush == "sparkle" ? 2 * radius + 3 : radius + (brush == "simple" ? 1 : 4);
            break;
        }
        case PaletteKnife:
            r = (toInt(std::round(g("strokeSize"))) / 2) * (4 - toInt(std::round(g("strokeDetail")))) + (g("softness") >= 0.5f ? 1 : 0);
            break;
        case PosterEdges: return 1 << 20; // seuil des contours sur toute l'image
        case SmudgeStick: r = toInt(g("strokeLength") * 1.5f) + 2; break;
        case Sponge: r = kuwaharaReach(1 + toSize(g("brushSize"))); break;
        case Underpainting: r = underpaintingBrush(e) / 2 + coverageSide(e) / 2; break;
        case Fresco:
        case Watercolor: return 1 << 20; // contraste sur toute l'image
        case AngledStrokes: r = toInt(std::round(g("strokeLength"))) / 2 + 2; break;
        case Crosshatch: r = (toInt(std::round(g("strokeLength"))) / 2 + 2) * toInt(std::round(g("strength"))); break;
        case DarkStrokes:
        case SumiE:
        case ChalkCharcoal:
        case Reticulation:
        case InkOutlines: return 1 << 20; // histogramme sur toute l'image
        case Spatter: r = toInt(std::ceil(g("sprayRadius") * 1.5f)) + 2; break;
        case SprayedStrokes: r = toInt(std::ceil(g("sprayRadius"))) + toInt(g("strokeLength") / 2) + 3; break;
        case Glass: r = GlassTexture(e).reach(); break;
        case OceanRipple: r = toInt(std::ceil(oceanAmplitude(e) + oceanDrift(e))) + 2; break;
        case PlasticWrap:
        case BasRelief: r = reliefMargin(e); break;
        case Chrome: return 1 << 20; // un reflet peut venir du bord opposé
        case GraphicPen: r = toInt(g("strokeLength") / 2) + 2; break;
        case HalftonePattern: return 1 << 20; // histogramme sur toute l'image
        case MosaicTiles: r = 1; break;
        case NotePaper: r = g("relief") > 0 ? 1 : 0; break;
        case Photocopy: r = 2 * toInt(std::round(g("detail"))); break;
        case Plaster: r = toInt(std::round(g("smoothness"))) / 2 + plasterMargin; break;
        case Stamp: r = 2 * stampRadius + stampRankRadius + 2 * (toInt(std::round(g("smoothness"))) / 2); break;
        case TornEdges: r = gs(1.0f); break;
        case WaterPaper: r = 2 * toInt(fiberLength(e) / 6) + 2; break;
        case AccentedEdges: r = edgesSpread(e); break;
        case GlowingEdges: r = 2 * edgesSpread(e); break; // un pixel transparent prend sa couleur jusqu'à une portée plus loin
        case Patchwork: r = patchSize(e) + 2 * (patchSize(e) / 6); break;
        case StainedGlass: r = toInt(std::ceil(glassCell(e) * e.scale * 2.5f)) + 2; break;
        default: break;
        }
        total += r;
    }
    return static_cast<int>(std::min<long>(total, 1 << 20));
}

// ---------------------------------------------------------------- calcul

namespace {

// Contraste du Grain (co de 0 à 1) : il déplace la couche la plus forte et les deux autres avec elle, la teinte reste. 0,5 est
// neutre, 0 serre tout près du gris moyen, 1 tranche net au milieu (PhotoCraft, grain_contrast)
Px grainContrast(Px p, float co)
{
    p = map(p, clamp01);
    const float m = std::max({p[0], p[1], p[2]}), flat = (118 + 20 * m) / 255;
    const float target = co <= 0.5f ? flat + (m - flat) * (co * 2) : co < 1 ? clamp01(0.5f + (m - 0.5f) / (2 - co * 2)) : m < 0.5f ? 0.0f : 1.0f;
    if (m <= 0) return {target, target, target}; // le noir n'a pas de teinte à garder
    return map(p, [&](float v) { return v / m * target; });
}

// Donne à chaque pixel transparent, à moins de rings d'un pixel visible, la couleur moyenne de ses voisins déjà connus, anneau par
// anneau : la couleur gardée sous la transparence ne fait pas de contour (PhotoCraft #28832)
void bleedIntoHidden(Pixels& c, const std::vector<uint8_t>& hidden, int w, int h, int rings)
{
    if (std::ranges::find(hidden, 1) == hidden.end()) return;
    std::vector<uint8_t> state(hidden.size()); // 0 : inconnu, 1 : connu, 2 : dans l'anneau en cours
    for (size_t i = 0; i < state.size(); ++i) {
        state[i] = !hidden[i];
        if (hidden[i]) c[i] = {0, 0, 0};
    }
    const auto near = [&](size_t i, const auto& each) {
        const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
        for (int ny = std::max(y - 1, 0); ny <= std::min(y + 1, h - 1); ++ny)
            for (int nx = std::max(x - 1, 0); nx <= std::min(x + 1, w - 1); ++nx) each(static_cast<size_t>(ny) * static_cast<size_t>(w) + static_cast<size_t>(nx));
    };
    std::vector<size_t> ring, next;
    const auto reachFrom = [&](size_t i) {
        near(i, [&](size_t j) {
            if (state[j] == 0) state[j] = 2, next.push_back(j);
        });
    };
    for (size_t i = 0; i < hidden.size(); ++i)
        if (!hidden[i]) reachFrom(i);
    std::vector<Px> colors;
    for (int r = 0; r < rings && !next.empty(); ++r) {
        ring.swap(next);
        next.clear();
        std::ranges::sort(ring); // l'ordre de l'image, pour des sommes qui ne dépendent pas du chemin
        colors.assign(ring.size(), {});
        for (size_t k = 0; k < ring.size(); ++k) {
            Px sum{0, 0, 0};
            float n = 0;
            near(ring[k], [&](size_t j) {
                if (state[j] != 1) return;
                for (size_t q = 0; q < 3; ++q) sum[q] += c[j][q];
                ++n;
            });
            colors[k] = map(sum, [n](float v) { return v / n; });
        }
        for (size_t k = 0; k < ring.size(); ++k) c[ring[k]] = colors[k], state[ring[k]] = 1;
        for (size_t i : ring) reachFrom(i);
    }
}

void applyEffect(const Effect& e, Win& win, const std::vector<uint8_t>& hidden, const Rect& bounds, SampleType sample, const FloatImage& px)
{
    const auto g = [&](const char* k) { return e.get(k); };
    const int w = win.w, h = win.h;
    const Px fg = e.foreground, bg = e.background;
    const size_t count = win.c.size();
    switch (e.filter) {
    // ---- Artistiques
    case ColoredPencil:
        if (sample == SampleType::U8) coloredPencil<uint8_t>(win, e);
        else coloredPencil<float>(win, e);
        break;
    case Cutout: cutout(win.c, win.w, win.h, static_cast<int>(std::round(g("numberOfLevels"))), g("edgeSimplicity"), g("edgeFidelity"), sample); break;
    case DryBrush: dryBrush(win, e); break;
    case FilmGrain: filmGrain(win, e, bounds); break;
    case NeonGlow: neonGlow(win, e); break;
    case PaintDaubs: paintDaubs(win, e); break;
    case PaletteKnife: paletteKnife(win, e); break;
    case PlasticWrap: plasticWrap(win, e, bounds); break;
    case PosterEdges: posterEdges(win, e); break;
    case RoughPastels: roughPastels(win, e, sample); break;
    case SmudgeStick: {
        lineBlur3(win.c, w, h, {1, 1}, toSize(g("strokeLength") * 1.5f));
        const float area = g("highlightArea"), inten = g("intensity");
        for (Px& p : win.c) p = highlights(map(p, [](float v) { return v * 0.8275f; }), std::ranges::max(p), area, inten); // le blanc fonce aussi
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
    case Underpainting:
        if (sample == SampleType::U8) underpainting(win, e);
        else underpaintingFloat(win, e);
        break;
    case Fresco:
        if (sample == SampleType::U8) fresco(win, e);
        else paintStrokes(win, e);
        break;
    case Watercolor:
        if (sample == SampleType::U8) watercolor(win, e);
        else paintStrokes(win, e);
        break;
    // ---- Contours
    case GlowingEdges:
        bleedIntoHidden(win.c, hidden, w, h, edgesSpread(e));
        galleryEdges(win, e);
        break;
    case AccentedEdges: galleryEdges(win, e); break;
    case AngledStrokes: angledStrokes(win, e); break;
    case Crosshatch: crosshatch(win, e); break;
    case DarkStrokes: darkStrokes(win, e); break;
    case InkOutlines: inkOutlines(win, e); break;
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
    case SumiE: sumiE(win, e); break;
    // ---- Distorsion
    case DiffuseGlow: diffuseGlow(win, e, bounds, px); break;
    case Glass: glass(win, e, bounds); break;
    case OceanRipple: {
        const float s = 2 * e.scale + g("rippleSize") * 1.2f, mag = oceanAmplitude(e), drift = oceanDrift(e);
        const Win src{win.x0, win.y0, w, h, win.c};
        // Le milieu du bruit est amorti : les pointes mesurées dépassent davantage la moyenne que le bruit seul (#31706)
        const auto shift = [&](float noise) {
            const float v = (noise - 0.5f) * 2;
            return v * (0.7f + 0.3f * std::abs(v)) * mag + drift;
        };
        each(win, [&](size_t i, int x, int y) {
            const float fx = static_cast<float>(x) / s, fy = static_cast<float>(y) / s;
            const float dx = shift(vnoise(fx, fy, 111)), dy = shift(vnoise(fx, fy, 112));
            win.c[i] = src.sample(static_cast<float>(x) + 0.5f + dx, static_cast<float>(y) + 0.5f + dy);
        });
        break;
    }
    // ---- Esquisse (premier plan : encre ; arrière-plan : papier)
    case BasRelief: basRelief(win, e, bounds); break;
    case ChalkCharcoal: chalkCharcoal(win, e, bounds); break;
    case Charcoal:
        if (sample == SampleType::U8) charcoal<uint8_t>(win, e);
        else charcoal<float>(win, e);
        break;
    case Chrome: chrome(win, e, sample); break;
    case ConteCrayon: conteCrayon(win, e); break;
    case GraphicPen: {
        const size_t r = toSize(g("strokeLength") / 2);
        const float bal = g("lightDarkBalance") / 100;
        const std::vector<float> l = win.tone();
        std::vector<float> n(count);
        each(win, [&](size_t i, int x, int y) { n[i] = hash01(x, y, 0, 151); });
        lineBlur(n.data(), 1, w, h, direction(e.choice("strokeDirection")), r);
        const float sd = 0.2887f / std::sqrt(static_cast<float>(2 * r + 1));
        // Deux couleurs seulement (#28809) : à l'équilibre 0 il n'y a pas d'encre, à 50 un gris donne sa part d'encre,
        // au-delà les tons moyens s'assombrissent sans que le blanc en reçoive
        const float start = std::min(2 * bal - 0.5f, 0.5f), darken = std::max(bal - 0.5f, 0.0f) * 0.6f;
        for (size_t i = 0; i < count; ++i) {
            const float noise = r == 0 ? n[i] - 0.5f : std::clamp((n[i] - 0.5f) / sd, -2.5f, 2.5f) * 0.16f;
            const float v = std::clamp(l[i], 0.0f, 1.0f);
            win.c[i] = v - darken * v * (1 - v) + noise < start ? fg : bg;
        }
        break;
    }
    case HalftonePattern: halftone(win, e, bounds, sample); break;
    case NotePaper: notePaper(win, e); break;
    case Photocopy: photocopy(win, e); break;
    case Plaster: plaster(win, e, bounds); break;
    case Reticulation: reticulation(win, e); break;
    case Stamp: stamp(win, e); break;
    case TornEdges: {
        const float bal = g("imageBalance") / 50, sm = g("smoothness"), con = g("contrast");
        std::vector<float> l = win.tone();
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
    case Craquelure: {
        const float sp = g("crackSpacing"), dep = g("crackDepth") / 10, bri = g("crackBrightness") / 10;
        const float cell = sp * 1.3f + e.scale, width = (0.8f + dep * 0.8f) * e.scale;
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
            // Bruit en cloche (Box-Muller) : la plupart des pixels bougent peu, quelques-uns beaucoup
            const auto bell = [&](uint32_t c) {
                return std::sqrt(-2 * std::log(1 - hash01(x, y, c, 218))) * std::cos(2 * std::numbers::pi_v<float> * hash01(x, y, c, 219)) * it * 0.1875f;
            };
            const Px p = win.c[i];
            const float fx = static_cast<float>(x), fy = static_cast<float>(y);
            Px q;
            if (ty == "soft") q = {p[0] + bell(0), p[1] + bell(1), p[2] + bell(2)};
            else if (ty == "sprinkles") q = hash01(x, y, 3, 211) < it ? bg : p;
            else if (ty == "clumped") q = map(p, [&](float v) { return v + (vnoise(fx / 2, fy / 2, 212) - 0.5f) * it * 1.2f; });
            else if (ty == "contrasty") q = map(p, [&](float v) { return (v - 0.5f) * (1 + it * 2) + 0.5f + hc(4) * it * 0.5f; });
            else if (ty == "enlarged")
                q = {p[0] + (vnoise(fx / 3, fy / 3, 213) - 0.5f) * it, p[1] + (vnoise(fx / 3, fy / 3, 214) - 0.5f) * it,
                     p[2] + (vnoise(fx / 3, fy / 3, 215) - 0.5f) * it};
            else if (ty == "stippled") {
                // Deux couleurs seulement ; la part de l'arrière-plan suit le milieu de la couche la plus forte et de la plus faible
                const float mid = (std::max({p[0], p[1], p[2]}) + std::min({p[0], p[1], p[2]})) / 2;
                q = hash01(x, y, 5, 211) < 0.08f + 0.92f * clamp01((mid - 0.25f) * 2) ? bg : fg;
            }
            else if (ty == "horizontal") q = map(p, [&](float v) { return v + (vnoise(fx / 25, fy, 216) - 0.5f) * it; });
            else if (ty == "vertical") q = map(p, [&](float v) { return v + (vnoise(fx, fy / 25, 217) - 0.5f) * it; });
            else if (ty == "speckle") q = hash01(x, y, 6, 211) < it * 0.1f ? mix(p, fg, 0.85f) : p;
            else q = {p[0] + hc(0) * it, p[1] + hc(1) * it, p[2] + hc(2) * it};
            win.c[i] = grainContrast(q, co);
        });
        break;
    }
    case MosaicTiles: mosaicTiles(win, e, bounds); break;
    case Patchwork: patchwork(win, e, bounds, px); break;
    case StainedGlass: stainedGlass(win, e, bounds); break;
    case Texturizer: galleryTexture(win, e); break;
    default: break;
    }
}

} // namespace

void apply(const std::vector<Effect>& effects, FloatImage& px, int w, int h, int x0, int y0, const Rect& bounds, SampleType sample)
{
    if (w <= 0 || h <= 0) return;
    if (std::none_of(effects.begin(), effects.end(), [](const Effect& e) { return e.visible; })) return;
    Win win{x0, y0, w, h, Pixels(static_cast<size_t>(w) * static_cast<size_t>(h))};
    each(win, [&](size_t i, int, int) { win.c[i] = {px[4 * i], px[4 * i + 1], px[4 * i + 2]}; });
    std::vector<uint8_t> hidden(win.c.size());
    for (size_t i = 0; i < hidden.size(); ++i) hidden[i] = px[4 * i + 3] <= 0;
    for (const Effect& e : effects) {
        cancellationPoint();
        if (e.visible) applyEffect(e, win, hidden, bounds, sample, px);
    }
    each(win, [&](size_t i, int, int) {
        for (size_t c = 0; c < 3; ++c) px[4 * i + c] = std::isfinite(win.c[i][c]) ? clamp01(win.c[i][c]) : 0.0f;
    });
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
        if (e.texture()) out += ";surface=" + e.texture()->encode();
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
            std::optional<std::string_view> surface;
            for (size_t i = 1; i < fields.size(); ++i) {
                const size_t eq = fields[i].find('=');
                if (eq == std::string_view::npos) return false;
                const std::string key(fields[i].substr(0, eq));
                const std::string_view value = fields[i].substr(eq + 1);
                if (key == "fg" || key == "bg" || key == "color") {
                    if (!parseColour(value, key == "fg" ? e.foreground : key == "bg" ? e.background : e.color)) return false;
                } else if (key == "visible") {
                    e.visible = value != "0";
                } else if (key == "surface") {
                    if (surface) return false;
                    surface = value;
                } else {
                    float v = 0;
                    if (!parseNumber(value, v) || !paramOf(f, key)) return false;
                    e.set(key, v);
                }
            }
            if (surface && !e.setTexture(*surface)) return false;
            out.push_back(std::move(e));
        }
    effects = std::move(out);
    return true;
}

std::vector<Effect> recorded(const std::vector<std::string>& values)
{
    std::vector<Effect> effects;
    for (const auto& field : values) {
        if (!field.starts_with("l:")) continue;
        const auto hash = field.find('#', 2);
        if (hash == std::string::npos || !decode(field.substr(hash + 1), effects)) return {};
        break;
    }
    return effects;
}

} // namespace img::gallery

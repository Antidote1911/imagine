#include "colorrange.h"

#include "adjust.h"
#include "colormanage.h"
#include "document.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

LabRange LabRange::grow(const std::array<float, 3>& lab) const
{
    LabRange r = *this;
    for (size_t k = 0; k < 3; ++k) {
        r.lo[k] = std::min(r.lo[k], lab[k]);
        r.hi[k] = std::max(r.hi[k], lab[k]);
    }
    return r;
}

LabRange LabRange::subtract(const std::array<float, 3>& lab, float fuzziness) const
{
    const float fz = std::isfinite(fuzziness) ? std::max(fuzziness, 0.0f) : 0.0f;
    LabRange r = *this;
    for (size_t k = 0; k < 3; ++k) {
        const float m = lab[k];
        const float w = k == 0 ? fz / 2.55f : fz * 256.0f / 255.0f / 3.0f;
        const float lo = r.lo[k], hi = r.hi[k];
        if (!std::isfinite(m)) continue;
        if (m > lo && m < hi) { // dedans : le bord le plus proche vient sur la valeur (le haut à égalité)
            if (m - lo < hi - m) r.lo[k] = m;
            else r.hi[k] = m;
            continue;
        }
        const float q = w / 5;
        if (q <= 0) continue;
        const float d = m <= lo ? lo - m : m - hi;
        const float n = std::floor(d / q) + 1;
        if (n > 5) continue;
        if (m <= lo) r.lo[k] = std::min(m + n * q, hi);
        else r.hi[k] = std::max(m - n * q, lo);
    }
    return r;
}

std::array<float, 3> quantizeLab8(const std::array<float, 3>& lab)
{
    return {std::round(lab[0] * 2.55f) / 2.55f, std::round(lab[1]), std::round(lab[2])};
}

static float labCoverage(const std::array<float, 3>& lab, const LabRange& range, float fuzziness, bool grid8)
{
    const auto outside = [](float v, float lo, float hi) { return std::max({lo - v, v - hi, 0.0f}); };
    if (std::isnan(fuzziness) || fuzziness <= 0) {
        const float d = std::max({outside(lab[0], range.lo[0], range.hi[0]) * 2.55f, outside(lab[1], range.lo[1], range.hi[1]),
                                  outside(lab[2], range.lo[2], range.hi[2])});
        return d < 0.5f ? 1.0f : 0.0f;
    }
    // Grille Lab 8 bits : un pas au-dessus de la boîte compte un demi-point de plus, un pas au-dessous un de moins
    const auto ab = [&](float v, float lo, float hi) {
        if (!grid8) return outside(v, lo, hi);
        return v > hi ? v - hi + 0.5f : v < lo ? std::max(lo - v - 0.5f, 0.0f) : 0.0f;
    };
    const float dl = outside(lab[0], range.lo[0], range.hi[0]) * 2.55f;
    const float da = 3 * ab(lab[1], range.lo[1], range.hi[1]);
    const float db = 3 * ab(lab[2], range.lo[2], range.hi[2]);
    const float t = std::max({dl, da, db}) / (fuzziness * 256.0f / 255.0f);
    const float v = t <= 0.5f ? 1 - 2 * t * t : t < 1 ? 2 * (1 - t) * (1 - t) : 0.0f;
    return std::clamp(std::floor(v * 256), 0.0f, 255.0f) / 255.0f;
}

float labRangeCoverage8(const std::array<float, 3>& lab, const LabRange& range, float fuzziness)
{
    return labCoverage(lab, range, fuzziness, true);
}

ColorRangeOptions colorRangeFor(const DocumentColor& c)
{
    ColorRangeOptions o;
    o.toLab = compositeToLab(c);
    o.grid8 = c.format.sample == SampleType::U8;
    return o;
}

std::array<float, 3> rangeLab(const std::array<float, 3>& rgb, const ColorRangeOptions& o)
{
    std::array<float, 3> lab;
    if (o.toLab) {
        o.toLab->exact(rgb.data(), lab.data());
        lab = {lab[0] * 100, lab[1] * 255 - 128, lab[2] * 255 - 128};
    } else lab = srgbToLab(rgb.data());
    return o.grid8 ? quantizeLab8(lab) : lab;
}

namespace {

float hueRange(const std::array<float, 3>& rgb, float center)
{
    const float mx = std::max({rgb[0], rgb[1], rgb[2]}), mn = std::min({rgb[0], rgb[1], rgb[2]});
    const float d = mx - mn;
    if (d <= 0) return 0;
    float h;
    if (mx == rgb[0]) h = std::fmod((rgb[1] - rgb[2]) / d + 6.0f, 6.0f);
    else if (mx == rgb[1]) h = (rgb[2] - rgb[0]) / d + 2;
    else h = (rgb[0] - rgb[1]) / d + 4;
    float dh = std::fmod(h * 60 - center + 720.0f, 360.0f);
    dh = std::min(dh, 360 - dh);
    return std::clamp(std::clamp(1 - dh / 60, 0.0f, 1.0f) * d * (2 - mx), 0.0f, 1.0f);
}

float skinTones(const std::array<float, 3>& c, float fuzziness)
{
    constexpr float CB = 104, CR = 158, ALONG = 22, ACROSS = 14;
    const float angle = -40.0f * 3.14159265f / 180.0f, sn = std::sin(angle), cs = std::cos(angle);
    const float ramp = std::max(fuzziness / 100.0f, 1e-3f);
    const float r = c[0] * 255, g = c[1] * 255, b = c[2] * 255;
    const float y = 0.299f * r + 0.587f * g + 0.114f * b;
    const float cb = 128 - 0.168736f * r - 0.331264f * g + 0.5f * b - CB;
    const float cr = 128 + 0.5f * r - 0.418688f * g - 0.081312f * b - CR;
    const float d = std::hypot((cs * cb + sn * cr) / ALONG, (cs * cr - sn * cb) / ACROSS);
    const float chroma = std::clamp(1 - (d - 1) / ramp, 0.0f, 1.0f);
    const float dark = std::clamp((y - 25) / 30, 0.0f, 1.0f);
    const float bright = std::clamp((250 - y) / 20, 0.0f, 1.0f);
    return chroma * dark * bright;
}

// Le ton lo..hi est pris en entier ; au-delà, une courbe en S descend à 0 sur share (Tolérance, 0 à 1) de la place qui reste
// à côté de la borne : lo niveaux dessous, 255 - hi dessus (mesures de PhotoCraft, #26931)
float toneRange(const std::array<float, 3>& c, float lo, float hi, float share)
{
    constexpr float onLimit = 1e-3f; // l'arrondi de la somme ne sort pas de la plage un gris posé sur sa borne
    const float tone = std::clamp(0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2], 0.0f, 1.0f) * 255;
    float out, room;
    if (tone < lo - onLimit) out = lo - tone, room = lo;
    else if (tone > hi + onLimit) out = tone - hi, room = 255 - hi;
    else return 1;
    const float width = share * room;
    if (out >= width) return 0;
    const float u = 1 - out / width;
    return u < 0.5f ? 2 * u * u : 1 - 2 * (1 - u) * (1 - u);
}

} // namespace

// Remplacement de couleur, groupes localisés (PhotoCraft #26049) : l'écart en Lab D50, la clarté ×2, a et b ×2,55, le plus
// grand des trois descend par une courbe de largeur tolérance × 256/255
static float clusterCoverage(const std::array<float, 3>& rgb, const std::array<float, 3>& sample, float fuzziness)
{
    const auto lab = [](std::array<float, 3> c) {
        for (float& v : c) v = std::clamp(v, 0.0f, 1.0f);
        return srgbToLab(c.data());
    };
    const auto p = lab(rgb), s = lab(sample);
    const float d = std::max({std::abs(p[0] - s[0]) * 2, std::abs(p[1] - s[1]) * 2.55f, std::abs(p[2] - s[2]) * 2.55f});
    if (std::isnan(fuzziness) || fuzziness <= 0) return d < 0.5f ? 1.0f : 0.0f;
    const float t = d / (fuzziness * 256 / 255), v = t <= 0.5f ? 1 - 2 * t * t : t < 1 ? 2 * (1 - t) * (1 - t) : 0.0f;
    return std::clamp(std::floor(v * 256), 0.0f, 255.0f) / 255;
}

float sampledCoverage(const std::array<float, 3>& rgb, float x, float y, const ColorRangeOptions& o)
{
    if (o.cluster) return clusterCoverage(rgb, *o.cluster, o.fuzziness);
    // Les pipettes quantifient avant les ajouts et retraits. Remplacement de couleur fournit encore
    // directement les bornes en Lab et les arrondit ici.
    const LabRange range = o.grid8 && !o.toLab ? LabRange{quantizeLab8(o.range.lo), quantizeLab8(o.range.hi)} : o.range;
    // Groupes de couleurs localisés : (1 − (distance / rayon)²)², plat près du clic, et une tolérance d'un dixième plus large
    // (mesures de PhotoCraft, #26955)
    const bool localized = o.localized && !o.at.empty();
    float k = labCoverage(rangeLab(rgb, o), range, localized ? o.fuzziness * 1.1f : o.fuzziness, o.grid8);
    if (localized && k > 0) {
        float near = std::numeric_limits<float>::infinity();
        for (const auto& s : o.at) near = std::min(near, (x - s[0]) * (x - s[0]) + (y - s[1]) * (y - s[1]));
        const float radius = std::max(*o.localized, 1.0f), fade = std::max(1 - near / (radius * radius), 0.0f);
        k *= fade * fade;
    }
    return k;
}

namespace {

using Rgb = std::array<float, 3>;
using Pixel = std::array<float, 4>;

Pixel straight(const uint8_t* p)
{
    if (!p[3]) return {};
    const float a = p[3];
    return {p[0] / a, p[1] / a, p[2] / a, a / 255};
}

// Les aperçus et le masque final interrogent la même couleur, dans les coordonnées du document.
// Sur un aplat, une seule conversion par le profil suffit, sauf si la position intervient.
struct Coverage {
    const ColorRangeOptions& o;
    Rgb previous{-1, -1, -1};
    float cached = 0;

    float match(const Rgb& c, int x, int y) const
    {
        const auto& t = o.tones;
        const float share = std::clamp(t.fuzziness, 0, 100) / 100.0f;
        switch (o.select) {
        case RangeSelect::Sampled: return sampledCoverage(c, static_cast<float>(x), static_cast<float>(y), o);
        case RangeSelect::Reds: return hueRange(c, 0);
        case RangeSelect::Yellows: return hueRange(c, 60);
        case RangeSelect::Greens: return hueRange(c, 120);
        case RangeSelect::Cyans: return hueRange(c, 180);
        case RangeSelect::Blues: return hueRange(c, 240);
        case RangeSelect::Magentas: return hueRange(c, 300);
        case RangeSelect::Highlights: return toneRange(c, t.highlights, 255, share);
        case RangeSelect::Midtones: return toneRange(c, std::min(t.midLow, t.midHigh), std::max(t.midLow, t.midHigh), share);
        case RangeSelect::Shadows: return toneRange(c, 0, t.shadows, share);
        case RangeSelect::OutOfGamut: return o.gamutDelta && o.gamutDelta(c) > kGamutThreshold ? 1.f : 0.f;
        case RangeSelect::SkinTones: return skinTones(c, std::min(o.fuzziness, 200.0f));
        }
        return 0;
    }

    uint8_t operator()(const Pixel& p, int x, int y)
    {
        float k = 0;
        if (p[3] > 0) {
            const Rgb c{p[0], p[1], p[2]};
            if (o.localized || c != previous) {
                cached = match(c, x, y);
                previous = c;
            }
            k = cached;
        }
        if (o.invert) k = 1 - k;
        return static_cast<uint8_t>(std::lround(std::clamp(k, 0.f, 1.f) * 255));
    }
};

// Un bloc à la fois, sans image intermédiaire de la taille du document. En 32 bits, repasser par
// la courbe du composite affichable, en flottant, avant la conversion ICC.
struct Block {
    std::vector<uint8_t> bytes;
    std::vector<float> values;
    bool linear = false;

    void read(const Document& doc, Rect r)
    {
        const size_t n = static_cast<size_t>(r.w) * r.h * 4;
        if (doc.color.format.plainRgb8()) {
            bytes.resize(n);
            doc.composite(r, bytes.data(), r.w * 4);
        } else {
            values.resize(n);
            doc.compositeNative(r, values.data());
            linear = linearLight(doc.color.format);
        }
    }

    Pixel at(size_t i) const
    {
        if (!bytes.empty()) return straight(bytes.data() + i * 4);
        const float* p = values.data() + i * 4;
        Pixel out{0, 0, 0, p[3]};
        for (int k = 0; k < 3; ++k) {
            const float v = std::min(1.f, std::max(0.f, p[k]));
            out[k] = linear ? linearToSrgb(v) : v;
        }
        return out;
    }
};

} // namespace

std::vector<uint8_t> colorRange(const uint8_t* rgba, int width, int height, std::ptrdiff_t stride, const ColorRangeOptions& o)
{
    std::vector<uint8_t> out(static_cast<size_t>(width) * height);
    Coverage coverage{o};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            out[static_cast<size_t>(y) * width + x] = coverage(straight(rgba + y * stride + x * 4), x, y);
    return out;
}

std::array<float, 3> rangeSample(const Document& doc, int x, int y)
{
    if (!doc.bounds().contains(x, y)) return {};
    Block block;
    block.read(doc, {x, y, 1, 1});
    const Pixel p = block.at(0);
    return {p[0], p[1], p[2]};
}

RangeImage rangeImage(const Document& doc, int maxSide)
{
    RangeImage image;
    const int w = doc.width(), h = doc.height();
    if (w <= 0 || h <= 0 || maxSide <= 0) return image;
    const int step = image.step = (std::max(w, h) - 1) / maxSide + 1;
    image.width = (w - 1) / step + 1;
    image.height = (h - 1) / step + 1;
    image.sourceWidth = w;
    image.sourceHeight = h;
    image.pixels.resize(static_cast<size_t>(image.width) * image.height);
    if (doc.hasSelection()) image.selection.resize(image.pixels.size());
    const int chunk = std::max(1, kTile / step);
    Block block;
    for (int y = 0; y < image.height; y += chunk) {
        const int endY = std::min(y + chunk, image.height);
        for (int x = 0; x < image.width; x += chunk) {
            const int endX = std::min(x + chunk, image.width);
            const Rect r{image.docX(x), image.docY(y), image.docX(endX - 1) - image.docX(x) + 1, image.docY(endY - 1) - image.docY(y) + 1};
            block.read(doc, r);
            for (int j = y; j < endY; ++j)
                for (int i = x; i < endX; ++i) {
                    const int dx = image.docX(i), dy = image.docY(j);
                    const size_t index = static_cast<size_t>(j) * image.width + i;
                    image.pixels[index] = block.at(static_cast<size_t>(dy - r.y) * r.w + (dx - r.x));
                    if (!image.selection.empty()) image.selection[index] = doc.selection().at(dx, dy);
                }
        }
    }
    return image;
}

std::vector<uint8_t> RangeImage::coverage(const ColorRangeOptions& o) const
{
    std::vector<uint8_t> out(pixels.size());
    Coverage eval{o};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const size_t i = static_cast<size_t>(y) * width + x;
            out[i] = eval(pixels[i], docX(x), docY(y));
            if (!selection.empty()) out[i] = std::min(out[i], selection[i]);
        }
    return out;
}

Mask colorRangeMask(const Document& doc, const ColorRangeOptions& o)
{
    Mask out(doc.width(), doc.height());
    const bool limited = doc.hasSelection();
    Coverage eval{o};
    Block block;
    for (int ty = 0; ty < out.tilesY(); ++ty)
        for (int tx = 0; tx < out.tilesX(); ++tx) {
            const auto* limit = limited ? doc.selection().tile(tx, ty) : nullptr;
            if (limited && !limit) continue;
            const Rect r = doc.bounds().intersected({tx * kTile, ty * kTile, kTile, kTile});
            block.read(doc, r);
            auto tile = std::make_shared<MaskTile>();
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    const size_t i = static_cast<size_t>(y) * kTile + x;
                    if (limit && !limit->v[i]) continue;
                    const uint8_t v = eval(block.at(static_cast<size_t>(y) * r.w + x), r.x + x, r.y + y);
                    tile->v[i] = limit ? std::min(v, limit->v[i]) : v;
                }
            out.setTile(tx, ty, std::move(tile));
        }
    out.normalize();
    return out;
}

} // namespace img

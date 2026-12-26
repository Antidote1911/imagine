#include "applyimage.h"

#include "colormanage.h"
#include "document.h"
#include "imagefile.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>

namespace img {

std::array<float, 3> applyBlend(const ApplyBlend& b, const std::array<float, 3>& base, const std::array<float, 3>& top)
{
    std::array<float, 3> out{};
    if (b.kind == ApplyBlend::Kind::Mode) {
        out = blendColors(b.mode, base, top);
    } else {
        const float sign = b.kind == ApplyBlend::Kind::Add ? 1.0f : -1.0f;
        for (size_t c = 0; c < 3; ++c) out[c] = (base[c] + sign * top[c]) / std::clamp(b.scale, 1.0f, 2.0f) + std::clamp(b.offset, -255.0f, 255.0f) / 255.0f;
    }
    for (float& v : out) v = std::clamp(v, 0.0f, 1.0f);
    return out;
}

float grayOf(const std::array<float, 3>& rgb)
{
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    const float y = 0.2225f * lin(rgb[0]) + 0.7169f * lin(rgb[1]) + 0.0606f * lin(rgb[2]);
    return std::clamp(std::pow(std::max(y, 0.0f), 1 / 2.2f), 0.0f, 1.0f);
}

std::vector<float> calculations(const std::vector<float>& s1, const std::vector<float>& s2, const ApplyBlend& b, float opacity, const std::vector<float>* weight)
{
    std::vector<float> out(s2.size());
    for (size_t i = 0; i < out.size() && i < s1.size(); ++i) {
        // Une seule couche : Couleur plus foncée et plus claire valent Obscurcir et Eclaircir
        ApplyBlend one = b;
        if (one.kind == ApplyBlend::Kind::Mode && one.mode == BlendMode::DarkerColor) one.mode = BlendMode::Darken;
        if (one.kind == ApplyBlend::Kind::Mode && one.mode == BlendMode::LighterColor) one.mode = BlendMode::Lighten;
        const float base = s2[i], top = s1[i];
        const float mixed = applyBlend(one, {base, base, base}, {top, top, top})[0];
        out[i] = std::clamp(base + (mixed - base) * opacity * (weight && i < weight->size() ? (*weight)[i] : 1.0f), 0.0f, 1.0f);
    }
    return out;
}

Rect applyImage(Plane& layer, const Rect& area, const Mask& selection, const std::vector<std::array<float, 3>>& source, int width,
                const ApplyBlend& b, float opacity, bool preserve, const std::vector<float>* weight, bool grayTarget, bool ink)
{
    if (area.empty() || width <= 0) return {};
    const bool masked = !selection.empty();
    // Ajout et Soustraction sans décalage, à pleine force : Photoshop tronque le quotient au niveau entier
    // ((50 + 255) / 2 = 152) quand la source est faite de niveaux entiers (PhotoCraft)
    const bool truncates = b.kind != ApplyBlend::Kind::Mode && b.offset == 0 && !masked && opacity >= 1 && !weight && !grayTarget;
    if (grayTarget && layer.pixels.color()) { // masque ou couche alpha en 16 ou 32 bits : ses valeurs exactes
        mapNativeRows(layer.pixels, *layer.pixels.color(), area.translated(-layer.x, -layer.y), [&](float* px, int n, int x, int y) {
            x += layer.x, y += layer.y;
            for (int i = 0; i < n; ++i, px += 2) {
                const size_t at = static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x + i);
                const float w = opacity * (masked ? selection.at(x + i, y) / 255.0f : 1.0f) * (weight ? (*weight)[at] : 1.0f);
                if (w <= 0) continue;
                const float v = std::clamp(px[0], 0.0f, 1.0f), base = ink ? 1 - v : v;
                const float out = std::clamp(base + (applyBlend(b, {base, base, base}, source[at])[0] - base) * w, 0.0f, 1.0f);
                px[0] = ink ? 1 - out : out;
            }
            return true;
        });
        return area;
    }
    const auto wholeLevel = [](float v) { return std::abs(v * 255.0 - std::round(v * 255.0)) <= 1e-3; };
    std::vector<uint8_t> row(static_cast<size_t>(area.w) * 4);
    for (int y = area.y; y < area.y + area.h; ++y) {
        layer.pixels.readRect({area.x - layer.x, y - layer.y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
        for (int x = 0; x < area.w; ++x) {
            const int dx = area.x + x;
            const size_t at = static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(dx);
            const float w = opacity * (masked ? selection.at(dx, y) / 255.0f : 1.0f) * (weight ? (*weight)[at] : 1.0f);
            uint8_t* p = row.data() + static_cast<size_t>(x) * 4;
            const float baseA = p[3] / 255.0f;
            if (w <= 0 || (preserve && baseA <= 0)) continue;
            const std::array<float, 3> top = source[at];
            std::array<float, 3> base{};
            for (size_t c = 0; c < 3; ++c) base[c] = ink ? 1 - p[c] / 255.0f : baseA > 0 ? p[c] / 255.0f / baseA : 0;
            std::array<float, 3> mixed = applyBlend(b, base, top);
            if (truncates && p[3] == 255 && std::all_of(top.begin(), top.end(), wholeLevel))
                for (float& v : mixed) v = static_cast<float>(std::floor(v * 255.0 + 1e-3) / 255.0);
            const float outA = preserve ? baseA : w + baseA * (1 - w);
            for (size_t c = 0; c < 3; ++c) {
                float v;
                if (preserve) {
                    v = base[c] + (mixed[c] - base[c]) * w;
                } else {
                    const float blended = top[c] + (mixed[c] - top[c]) * baseA;
                    v = outA > 0 ? (w * blended + baseA * (1 - w) * base[c]) / outA : 0;
                }
                if (ink) v = 1 - v;
                p[c] = static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * outA * 255.0f));
            }
            p[3] = static_cast<uint8_t>(std::lround(outA * 255.0f));
        }
        layer.pixels.writeRect({area.x - layer.x, y - layer.y, area.w, 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
    }
    return area;
}

// ---------------------------------------------------------------- sources et cibles de tous les modes

namespace {
// Rectangle d'un tampon en valeurs droites du document ; en RVB 8 bits, celles de l'image même
void readStraight(const TileBuffer& b, const DocumentColor& c, Rect r, float* out)
{
    if (!c.format.plainRgb8()) return readNative(b, c, r, out);
    std::vector<uint8_t> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    b.readRect(r, px.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
    for (size_t i = 0; i < px.size(); i += 4) {
        for (size_t k = 0; k < 3; ++k) out[i + k] = px[i + 3] ? px[i + k] / static_cast<float>(px[i + 3]) : 0;
        out[i + 3] = px[i + 3] / 255.0f;
    }
}

void writeStraight(TileBuffer& b, const DocumentColor& c, Rect r, const float* in)
{
    if (!c.format.plainRgb8()) return writeNative(b, c, r, in);
    std::vector<uint8_t> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    for (size_t i = 0; i < px.size(); i += 4) {
        for (size_t k = 0; k < 3; ++k) px[i + k] = static_cast<uint8_t>(std::lround(std::clamp(in[i + k], 0.0f, 1.0f) * in[i + 3] * 255.0f));
        px[i + 3] = static_cast<uint8_t>(std::lround(in[i + 3] * 255.0f));
    }
    b.writeRect(r, px.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
}

float toneOf(ColorMode m, float v) { return m == ColorMode::Cmyk ? 1 - v : v; } // encre ou ton, dans les deux sens
} // namespace

static SourcePlanes sourceRows(const Document& doc, int layer, int channel, bool invert, int y0, int h)
{
    const int w = doc.width();
    const PixelFormat f = doc.color.format;
    const auto colors = static_cast<size_t>(f.colors()), n = static_cast<size_t>(f.channels());
    const size_t pixels = static_cast<size_t>(w) * static_cast<size_t>(h);
    SourcePlanes out{f.mode, f.plainRgb8(), {}};
    const Layer* l = layer >= 0 && layer < doc.layerCount() ? &doc.layer(layer) : nullptr;
    const bool composite = channel == 0 && colors > 1;
    out.planes.assign(composite ? colors : 1, std::vector<float>(pixels, 0.f));
    const LayerMask* mask = nullptr;
    bool ink = false;
    if (channel >= kSourceAlpha) {
        const auto k = static_cast<size_t>(channel - kSourceAlpha);
        if (k >= doc.channels.size()) return out;
        mask = &doc.channels[k].plane;
        ink = doc.channels[k].spot;
    } else if (channel == kSourceMask) {
        if (!l || !l->mask) return out;
        mask = &*l->mask;
    }
    const size_t wanted = channel == kSourceTransparency ? colors : composite || channel == 0 ? 0 : static_cast<size_t>(channel - 1);
    constexpr int kBand = 64;
    parallelFor(static_cast<size_t>((h + kBand - 1) / kBand), [&](size_t band) {
        const int start = static_cast<int>(band) * kBand;
        const Rect r{0, y0 + start, w, std::min(kBand, h - start)};
        size_t at = static_cast<size_t>(start) * static_cast<size_t>(w);
        if (channel == kSourceSelection) {
            std::vector<uint8_t> row(static_cast<size_t>(w));
            for (int y = r.y; y < r.bottom(); ++y) {
                doc.selection().readRow(y, 0, w, row.data());
                for (uint8_t v : row) out.planes[0][at++] = v / 255.f;
            }
            return;
        }
        if (mask) {
            std::vector<float> row(static_cast<size_t>(w));
            for (int y = r.y; y < r.bottom(); ++y) {
                // Masques composés : ce qu'ils donnent ensemble. Un masque seul garde ses valeurs, sans densité ni contour
                if (mask->composed() || mask->inverted) readEffectiveMaskRow(*mask, doc.bounds(), 0, y, w, row.data());
                else readMaskRow(*mask, 0, y, w, row.data());
                for (const float v : row) out.planes[0][at++] = ink ? 1 - v : v;
            }
            return;
        }
        // Un calque de réglage ou de remplissage couvre toute l'image (PhotoCraft)
        if (l && !l->hasPixels() && !l->group && channel == kSourceTransparency) {
            std::fill_n(out.planes[0].begin() + static_cast<std::ptrdiff_t>(at), static_cast<size_t>(w) * static_cast<size_t>(r.h), 1.f);
            return;
        }
        std::vector<float> px(static_cast<size_t>(w) * static_cast<size_t>(r.h) * n, 0.f);
        if (l) {
            if (l->hasPixels()) readStraight(l->pixels, doc.color, r.translated(-l->x, -l->y), px.data());
        } else if (out.rgb8) {
            std::vector<uint8_t> p(px.size());
            doc.composite(r, p.data(), static_cast<std::ptrdiff_t>(w) * 4);
            for (size_t i = 0; i < p.size(); i += 4) {
                for (size_t k = 0; k < 3; ++k) px[i + k] = p[i + 3] ? p[i + k] / static_cast<float>(p[i + 3]) : 0;
                px[i + 3] = p[i + 3] / 255.0f;
            }
        } else mergedNative(doc, r, px.data());
        for (size_t i = 0; i < px.size(); i += n, ++at) {
            if (composite)
                for (size_t k = 0; k < colors; ++k) out.planes[k][at] = px[i + k];
            else out.planes[0][at] = wanted == colors ? px[i + wanted] : toneOf(f.mode, px[i + std::min(wanted, colors - 1)]);
        }
    });
    if (invert)
        for (std::vector<float>& p : out.planes)
            for (float& v : p) v = 1 - v;
    return out;
}

SourcePlanes sourcePlanes(const Document& doc, int layer, int channel, bool invert)
{
    return sourceRows(doc, layer, channel, invert, 0, doc.height());
}

static std::vector<float> grayRows(const Document& doc, int layer, int channel, bool invert, int y0, int h)
{
    SourcePlanes s = sourceRows(doc, layer, channel, false, y0, h);
    std::vector<float> out;
    if (s.planes.size() == 1) out = std::move(s.planes[0]);
    else {
        // RVB 8 bits sRVB : par le profil Gris gamma 2,2 ; ailleurs, la luminosité (PhotoCraft)
        const IccProfilePtr profile = s.rgb8 ? documentProfile(doc.color) : nullptr;
        const bool managed = profile && profile->hash() == IccProfile::builtin("srgb")->hash();
        const size_t colors = s.planes.size();
        out.resize(s.planes[0].size());
        constexpr size_t kPart = 1 << 16;
        parallelFor((out.size() + kPart - 1) / kPart, [&](size_t part) {
            for (size_t i = part * kPart; i < std::min(out.size(), (part + 1) * kPart); ++i) {
                if (managed) {
                    out[i] = grayOf({s.planes[0][i], s.planes[1][i], s.planes[2][i]});
                    continue;
                }
                std::array<float, 5> px{};
                for (size_t k = 0; k < colors; ++k) px[k] = s.planes[k][i];
                px[colors] = 1;
                const std::array<float, 4> c = pixelToRgba(doc.color.format, px.data(), doc.color.cmyk.get());
                out[i] = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
            }
        });
    }
    if (invert)
        for (float& v : out) v = 1 - v;
    return out;
}

std::vector<float> grayPlane(const Document& doc, int layer, int channel, bool invert)
{
    return grayRows(doc, layer, channel, invert, 0, doc.height());
}

std::vector<float> Calculation::run(const std::atomic_bool* cancel) const
{
    const auto stopped = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    if (stopped() || !sources[0].doc || !sources[1].doc) return {};
    const Rect bounds = sources[0].doc->bounds();
    if (bounds.empty() || bounds != sources[1].doc->bounds() || (mask.doc && bounds != mask.doc->bounds())) return {};
    // Seule la couche résultat occupe toute l’image. Limiter aussi la mémoire par fil sur les grands scans.
    const int rows = std::clamp(65536 / bounds.w, 1, 64);
    std::vector<float> out(static_cast<size_t>(bounds.w) * static_cast<size_t>(bounds.h));
    parallelFor(static_cast<size_t>((bounds.h + rows - 1) / rows), [&](size_t band) {
        if (stopped()) return;
        const int y = static_cast<int>(band) * rows, h = std::min(rows, bounds.h - y);
        const auto read = [=](const CalculationSource& s) { return grayRows(*s.doc, s.layer, s.channel, s.invert, y, h); };
        const auto first = read(sources[0]);
        const bool same = sources[0] == sources[1];
        const auto second = same ? std::vector<float>{} : read(sources[1]);
        if (stopped()) return;
        const auto weight = mask.doc ? read(mask) : std::vector<float>{};
        const auto result = calculations(first, same ? first : second, blend, opacity, mask.doc ? &weight : nullptr);
        std::copy(result.begin(), result.end(), out.data() + static_cast<size_t>(y) * static_cast<size_t>(bounds.w));
    });
    if (stopped()) return {};
    return out;
}

std::vector<float> maskSource(const Document& doc, int layer, int channel, bool invert)
{
    if (doc.color.format.mode == ColorMode::Cmyk) return grayPlane(doc, layer, channel, invert);
    SourcePlanes s = sourcePlanes(doc, layer, channel, invert);
    const auto n = static_cast<float>(s.planes.size());
    if (s.planes.size() > 1)
        for (size_t i = 0; i < s.planes[0].size(); ++i) {
            for (size_t k = 1; k < s.planes.size(); ++k) s.planes[0][i] += s.planes[k][i];
            s.planes[0][i] /= n;
        }
    return std::move(s.planes[0]);
}

Rect applyImage(Plane& layer, const DocumentColor& color, const Rect& area, const Mask& selection, const SourcePlanes& source, int width,
                const ApplyBlend& b, float opacity, bool preserve, const std::vector<float>* weight)
{
    if (area.empty() || width <= 0 || source.planes.empty()) return {};
    const PixelFormat f = color.format;
    const auto colors = static_cast<size_t>(f.colors()), n = static_cast<size_t>(f.channels());
    const bool masked = !selection.empty(), several = source.planes.size() > 1;
    const bool truncates = b.kind != ApplyBlend::Kind::Mode && b.offset == 0 && !masked && opacity >= 1 && !weight && f.plainRgb8() && source.rgb8;
    const auto wholeLevel = [](float v) { return std::abs(v * 255.0 - std::round(v * 255.0)) <= 1e-3; };
    // Une composite CMJN posée sur un autre mode : chaque ton est assombri par le Noir, qui seul reste donc noir
    const bool blackens = source.mode == ColorMode::Cmyk && f.mode != ColorMode::Cmyk && source.planes.size() > 3;
    ApplyBlend each = b;
    const bool wholePixel = b.kind == ApplyBlend::Kind::Mode && f.mode == ColorMode::Rgb && (b.mode == BlendMode::DarkerColor || b.mode == BlendMode::LighterColor);
    if (b.kind == ApplyBlend::Kind::Mode && !wholePixel) {
        if (b.mode == BlendMode::DarkerColor) each.mode = BlendMode::Darken;
        if (b.mode == BlendMode::LighterColor) each.mode = BlendMode::Lighten;
    }
    // Par bandes alignées sur les tuiles du calque : chacune n'est refaite qu'une fois
    for (int y0 = area.y; y0 < area.bottom();) {
        const int y1 = std::min(area.bottom(), (floorDiv(y0 - layer.y, kTile) + 1) * kTile + layer.y);
        const Rect r{area.x, y0, area.w, y1 - y0}, local = r.translated(-layer.x, -layer.y);
        y0 = y1;
        std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n);
        readStraight(layer.pixels, color, local, px.data());
        parallelFor(static_cast<size_t>(r.h), [&](size_t line) {
            float* p = px.data() + line * static_cast<size_t>(r.w) * n;
            const int dy = r.y + static_cast<int>(line);
            for (int dx = r.x; dx < r.right(); ++dx, p += n) {
                const size_t at = static_cast<size_t>(dy) * static_cast<size_t>(width) + static_cast<size_t>(dx);
                const float w = opacity * (masked ? selection.at(dx, dy) / 255.0f : 1.0f) * (weight ? (*weight)[at] : 1.0f);
                const float baseA = std::clamp(p[colors], 0.0f, 1.0f);
                if (w <= 0 || (preserve && baseA <= 0)) continue;
                const float k = blackens ? 1 - source.planes[3][at] : 1;
                std::array<float, 4> base{}, top{}, mixed{};
                for (size_t c = 0; c < colors; ++c) {
                    base[c] = toneOf(f.mode, p[c]);
                    top[c] = several ? toneOf(source.mode, source.planes[c < source.planes.size() ? c : 0][at]) * k : source.planes[0][at];
                }
                if (wholePixel) { // luminosités exactes, sans l'arrondi des calques (PhotoCraft)
                    const auto lum = [](const std::array<float, 4>& v) { return 0.3f * v[0] + 0.59f * v[1] + 0.11f * v[2]; };
                    mixed = (b.mode == BlendMode::DarkerColor ? lum(top) < lum(base) : lum(top) > lum(base)) ? top : base;
                } else if (colors >= 3) {
                    const std::array<float, 3> m = applyBlend(each, {base[0], base[1], base[2]}, {top[0], top[1], top[2]});
                    std::copy(m.begin(), m.end(), mixed.begin());
                } else mixed[0] = applyBlend(each, {base[0], base[0], base[0]}, {top[0], top[0], top[0]})[0];
                if (colors == 4) mixed[3] = applyBlend(each, {base[3], base[3], base[3]}, {top[3], top[3], top[3]})[0];
                if (truncates && baseA >= 1 && std::all_of(top.begin(), top.begin() + static_cast<std::ptrdiff_t>(colors), wholeLevel))
                    for (float& v : mixed) v = static_cast<float>(std::floor(v * 255.0 + 1e-3) / 255.0);
                const float outA = preserve ? baseA : w + baseA * (1 - w);
                for (size_t c = 0; c < colors; ++c) {
                    const float v = preserve ? base[c] + (mixed[c] - base[c]) * w
                                             : (w * (top[c] + (mixed[c] - top[c]) * baseA) + baseA * (1 - w) * base[c]) / outA;
                    p[c] = toneOf(f.mode, v);
                }
                p[colors] = outA;
            }
        });
        writeStraight(layer.pixels, color, local, px.data());
    }
    layer.pixels.pruneEmpty();
    return area;
}

} // namespace img

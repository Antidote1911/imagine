#include "readout.h"

#include "colormanage.h"
#include "document.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

namespace img {

namespace {
std::array<float, 3> unit(const std::array<float, 3>& c)
{
    std::array<float, 3> o;
    for (size_t i = 0; i < 3; ++i) o[i] = std::isfinite(c[i]) ? std::clamp(c[i], 0.f, 1.f) : 0.f;
    return o;
}
long step8(float v) { return std::lround(std::clamp(v, 0.f, 1.f) * 255.f); }
} // namespace

const CmykSpace* workingCmyk()
{
    const std::string& name = colorSettings().cmyk;
    if (name == "coated-cmyk") return nullptr; // celui de color.h
    // Gardés : quelques profils au plus, et l'appelant tient un pointeur nu
    static std::mutex lock;
    static std::map<std::string, std::shared_ptr<const CmykSpace>> known;
    const std::lock_guard guard(lock);
    const auto it = known.find(name);
    return (it != known.end() ? it : known.emplace(name, cmykSpaceFor(workingProfile(ColorMode::Cmyk))).first)->second.get();
}

const CmykSpace* cmykOf(const DocumentColor& c) { return c.format.mode == ColorMode::Cmyk && c.cmyk ? c.cmyk.get() : workingCmyk(); }

std::optional<std::array<float, 3>> nearestPrintable(const std::array<float, 3>& rgb, const CmykSpace* space, float threshold)
{
    const std::array<float, 3> in = unit(rgb), back = unit(cmykToRgb(rgbToCmyk(in, space), space));
    const auto a = srgbToLab(in), b = srgbToLab(back);
    const float de = std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
    if (de > threshold) return back;
    return std::nullopt;
}

std::optional<std::array<float, 3>> printableWarning(const std::array<float, 3>& rgb, const CmykSpace* space)
{
    const auto near = nearestPrintable(rgb, space);
    if (!near) return std::nullopt;
    for (size_t i = 0; i < 3; ++i)
        if (std::abs(step8((*near)[i]) - step8(rgb[i])) > 1) return near;
    return std::nullopt;
}

std::array<float, 3> webSafe(const std::array<float, 3>& rgb)
{
    std::array<float, 3> o = unit(rgb);
    for (float& v : o) v = std::round(v * 5.f) / 5.f;
    return o;
}

std::optional<std::array<float, 3>> notWebSafe(const std::array<float, 3>& rgb)
{
    const auto near = webSafe(rgb);
    for (size_t i = 0; i < 3; ++i)
        if (step8(near[i]) != step8(rgb[i])) return near;
    return std::nullopt;
}

Readout readoutOfRgb(const std::array<float, 3>& rgb, float alpha, const CmykSpace* space)
{
    Readout r;
    r.rgb = unit(rgb);
    r.linear = r.rgb;
    r.cmyk = rgbToCmyk(r.rgb, space);
    r.lab = srgbToLab(r.rgb);
    r.gray = 0.3f * r.rgb[0] + 0.59f * r.rgb[1] + 0.11f * r.rgb[2];
    r.alpha = alpha;
    r.printable = !nearestPrintable(r.rgb, space, kInfoGamut);
    return r;
}

Readout readoutOf(const DocumentColor& c, const float* px)
{
    const CmykSpace* space = cmykOf(c);
    const auto rgba = pixelToRgba(c.format, px, space);
    std::array<float, 3> rgb{rgba[0], rgba[1], rgba[2]};
    if (linearLight(c.format))
        for (float& v : rgb) v = linearToSrgb(v);
    if (c.format.mode == ColorMode::Duotone && c.duotone) rgb = c.duotone->render(rgb[0]); // la couleur imprimée
    Readout r = readoutOfRgb(rgb, rgba[3], space);
    r.format = c.format;
    const int n = c.format.colors();
    if (linearLight(c.format))
        for (size_t i = 0; i < 3; ++i) r.linear[i] = px[n == 1 ? 0 : i];
    switch (c.format.mode) { // les valeurs gardées elles-mêmes, sans aller et retour
    case ColorMode::Cmyk:
        for (size_t i = 0; i < 4; ++i) r.cmyk[i] = std::clamp(px[i], 0.f, 1.f);
        r.printable = true; // des encres : toujours imprimables
        break;
    case ColorMode::Lab: r.lab = {px[0] * 100.f, px[1] * 255.f - 128.f, px[2] * 255.f - 128.f}; break;
    case ColorMode::Bitmap:
    case ColorMode::Grayscale:
    case ColorMode::Duotone: r.gray = std::clamp(linearLight(c.format) ? linearToSrgb(px[0]) : px[0], 0.f, 1.f); break;
    default: break;
    }
    return r;
}

std::optional<Readout> averageReadout(const DocumentColor& c, const float* px, size_t n)
{
    const auto channels = static_cast<size_t>(c.format.channels()), colors = channels - 1;
    const float levels = c.format.sample == SampleType::U8 ? 255.f : c.format.sample == SampleType::U16 ? 65535.f : 1.f;
    std::array<double, 4> sum{};
    double alpha = 0;
    for (size_t i = 0; i < n; ++i) {
        const float* p = px + i * channels;
        if (!std::isfinite(p[colors]) || p[colors] <= 0 || !std::all_of(p, p + colors, [](float v) { return std::isfinite(v); })) continue;
        const double a = std::min(p[colors], 1.f);
        // Retrouver les niveaux avant la somme : multiplier la moyenne normalisée après coup peut
        // décaler un demi-niveau exact de part ou d’autre de la limite (PhotoCraft #16131).
        for (size_t k = 0; k < colors; ++k) {
            const float scaled = p[k] * levels;
            sum[k] += (std::isfinite(scaled) ? double(scaled) : double(p[k]) * levels) * a;
        }
        alpha += a;
    }
    if (alpha <= 0) return std::nullopt;
    float mean[5];
    for (size_t k = 0; k < colors; ++k) {
        double v = sum[k] / alpha;
        if (c.format.sample != SampleType::F32) {
            v = std::clamp(v, 0., double(levels));
            const double lower = std::floor(v);
            const double frac = v - lower;
            v = lower + (frac > 0.5 || (frac == 0.5 && static_cast<int>(lower) % 2 != 0) ? 1 : 0);
        }
        mean[k] = static_cast<float>(v) / levels;
    }
    mean[colors] = static_cast<float>(alpha / static_cast<double>(n));
    if (c.format.sample != SampleType::F32) mean[colors] = std::round(mean[colors] * levels) / levels;
    return readoutOf(c, mean);
}

std::optional<Document> sampledDocument(const Document& doc, SampleLayers which)
{
    const int active = doc.activeOrNone();
    if (which == SampleLayers::Current) {
        if (active < 0) return std::nullopt;
        std::vector<Layer> solo;
        for (int k = doc.subtreeStart(active); k <= active; ++k) {
            solo.push_back(doc.layer(k));
            solo.back().depth -= doc.depth(active);
        }
        Layer& l = solo.back();
        l.clipped = false;
        l.opacity = 255;
        if (!l.unfilled()) l.fillOpacity = 255;
        l.blend = BlendMode::Normal;
        if (!l.group) {
            l.visible = true;
            // Le masque laisse tout voir mais reste : un calque de remplissage cadre son dégradé ou son motif d'après lui
            if (l.mask) {
                l.mask->more.clear();
                l.mask->op = MaskOp::Intersect;
                l.mask->density = l.mask->feather = 0;
            }
        }
        Document out = doc;
        out.restore(std::move(solo), active - doc.subtreeStart(active));
        return out;
    }
    const bool below = which == SampleLayers::CurrentAndBelow || which == SampleLayers::CurrentAndBelowNoAdjustments;
    if (below && active < 0) return std::nullopt;
    Document out = doc;
    if (below) out.hideLayersAbove(active);
    if (which == SampleLayers::AllNoAdjustments || which == SampleLayers::CurrentAndBelowNoAdjustments)
        for (int k = 0; k < out.layerCount(); ++k)
            if (out.layer(k).isAdjustment() || out.layer(k).filterLayer) out.layer(k).visible = false;
    return out;
}

} // namespace img

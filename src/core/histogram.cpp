#include "histogram.h"

#include <algorithm>
#include <cmath>

namespace img {

void addToHistogram(Histogram& h, const uint8_t* rgba, int n, const uint8_t* cover)
{
    for (int i = 0; i < n; ++i) {
        if (cover && cover[i] == 0) continue;
        ++h.pixels;
        const uint8_t* p = rgba + static_cast<size_t>(i) * 4;
        if (p[3] == 0) continue; // seuls les pixels visibles sont dans les couches
        const auto u = [p](int c) { return p[3] == 255 ? c : std::min(255, (c * 255 + p[3] / 2) / p[3]); };
        const int r = u(p[0]), g = u(p[1]), b = u(p[2]);
        ++h.bins[1][r];
        ++h.bins[2][g];
        ++h.bins[3][b];
        ++h.bins[0][(r + g + b) / 3];
        ++h.bins[4][std::clamp(static_cast<int>(std::lround(0.30 * r + 0.59 * g + 0.11 * b)), 0, 255)];
    }
}

void addToHistogram(Histogram& h, const DocumentColor& c, const float* px, int n, const uint8_t* cover)
{
    const auto bin = [](float v) { return static_cast<size_t>(std::lround((v > 0.f ? std::min(v, 1.f) : 0.f) * 255.f)); };
    const auto channels = static_cast<size_t>(c.format.channels()), colors = channels - 1;
    const CmykSpace* space = c.cmyk.get();
    const bool light = linearLight(c.format), lab = c.format.mode == ColorMode::Lab, cmyk = c.format.mode == ColorMode::Cmyk;
    const float* last = nullptr;
    size_t level[6] = {};
    for (int i = 0; i < n; ++i) {
        if (cover && cover[i] == 0) continue;
        ++h.pixels;
        const float* p = px + static_cast<size_t>(i) * channels;
        if (!(p[colors] > 0)) continue;
        if (!last || !std::equal(p, p + colors, last)) { // même couleur que le pixel d'avant : mêmes niveaux
            last = p;
            auto rgba = pixelToRgba(c.format, p, space);
            if (light)
                for (size_t k = 0; k < 3; ++k) rgba[k] = linearToSrgb(rgba[k]);
            const auto u = [](float v) { return v > 0.f ? std::min(v, 1.f) : 0.f; };
            level[4] = bin(0.30f * u(rgba[0]) + 0.59f * u(rgba[1]) + 0.11f * u(rgba[2]));
            if (cmyk) {
                for (size_t k = 0; k < 4; ++k) level[k == 3 ? 5 : k + 1] = bin(1.f - p[k]);
                level[0] = bin(1.f - (p[0] + p[1] + p[2] + p[3]) / 4.f);
            } else if (lab) {
                for (size_t k = 0; k < 3; ++k) level[k] = bin(p[k]);
            } else {
                for (size_t k = 0; k < 3; ++k) level[k + 1] = bin(rgba[k]);
                level[0] = (level[1] + level[2] + level[3]) / 3;
            }
        }
        for (size_t k = 0; k < 6; ++k)
            if (cmyk || (k != 5 && !(lab && k == 3))) ++h.bins[k][level[k]];
    }
}

HistogramStats histogramStats(const std::array<uint32_t, 256>& bins, int lo, int hi)
{
    HistogramStats s;
    if (lo > hi) std::swap(lo, hi);
    lo = std::clamp(lo, 0, 255);
    hi = std::clamp(hi, 0, 255);
    uint64_t total = 0;
    double sum = 0, sq = 0;
    for (int i = 0; i < 256; ++i) {
        total += bins[i];
        sum += static_cast<double>(bins[i]) * i;
        sq += static_cast<double>(bins[i]) * i * i;
    }
    if (total == 0) return s;
    s.mean = sum / static_cast<double>(total);
    s.stdDev = std::sqrt(std::max(0.0, sq / static_cast<double>(total) - s.mean * s.mean));
    uint64_t acc = 0;
    const uint64_t half = (total + 1) / 2;
    for (int i = 0; i < 256; ++i) {
        acc += bins[i];
        if (acc >= half) {
            s.median = i;
            break;
        }
    }
    uint64_t upTo = 0;
    for (int i = 0; i <= hi; ++i) {
        upTo += bins[i];
        if (i >= lo) s.count += bins[i];
    }
    s.percentile = 100.0 * static_cast<double>(upTo) / static_cast<double>(total);
    return s;
}

} // namespace img

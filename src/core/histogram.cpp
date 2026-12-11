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

#include "stack.h"

#include "parallel.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace img {

namespace {

// Codage sRGB, dans lequel PhotoCraft (d'après Photoshop) écrit les statistiques d'un document 8 bits
float encoded(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    return static_cast<float>(v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055);
}

float entropy(const std::vector<float>& v)
{
    std::array<uint32_t, 256> counts{};
    for (float x : v) ++counts[static_cast<size_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * 255.0f))];
    const float n = static_cast<float>(v.size());
    float h = 0;
    for (uint32_t c : counts) // dans l'ordre des valeurs, comme PhotoCraft (résultat déterministe)
        if (c) {
            const float p = static_cast<float>(c) / n;
            h += -p * std::log2(p);
        }
    return h;
}

} // namespace

float stackValue(std::vector<float>& v, StackStat s, bool real)
{
    if (v.empty()) return 0;
    const float n = static_cast<float>(v.size());
    switch (s) {
    case StackStat::Summation: {
        float sum = 0;
        for (float x : v) sum += x;
        return real ? sum : encoded(sum); // écrêtée puis codée hors du 32 bits (PhotoCraft #26642)
    }
    case StackStat::Minimum: return *std::min_element(v.begin(), v.end());
    case StackStat::Maximum: return *std::max_element(v.begin(), v.end());
    case StackStat::Range: return *std::max_element(v.begin(), v.end()) - *std::min_element(v.begin(), v.end());
    case StackStat::Median: {
        const size_t k = v.size();
        std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k / 2), v.end());
        const float mid = v[k / 2];
        if (k % 2) return mid;
        return (*std::max_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k / 2)) + mid) / 2;
    }
    case StackStat::Entropy: return v.size() < 2 ? 0.0f : real ? entropy(v) / std::log2(n) : encoded(entropy(v));
    default: break;
    }
    if (s == StackStat::Mean) {
        float sum = 0;
        for (float x : v) sum += x;
        return sum / n;
    }
    if (real) {
        double mean = 0;
        for (float x : v) mean += x;
        mean /= n;
        const auto m = [&](int k) {
            double sum = 0;
            for (float x : v) sum += std::pow(x - mean, k);
            return sum / n;
        };
        const double var = m(2), sd = std::sqrt(var);
        switch (s) {
        case StackStat::Variance: return static_cast<float>(var);
        case StackStat::StandardDeviation: return static_cast<float>(sd);
        case StackStat::Skewness: return sd < 1e-6 ? 0.5f : static_cast<float>(std::clamp(m(3) / (var * sd) / 4 + 0.5, 0.0, 1.0));
        case StackStat::Kurtosis: return var < 1e-12 ? 0.0f : static_cast<float>(std::clamp(m(4) / (var * var) / 10, 0.0, 1.0));
        default: return 0;
        }
    }
    // Statistiques d'échantillon (diviseur n − 1) ; rien avec un seul échantillon ou un écart qui n'est qu'un arrondi
    const auto [lo, hi] = std::minmax_element(v.begin(), v.end());
    if (v.size() < 2 || *hi - *lo < 0.25f / 65535) return 0;
    double mean = 0;
    for (float x : v) mean += x;
    mean /= n;
    const auto moment = [&](int k) {
        double sum = 0;
        for (float x : v) sum += std::pow(x - mean, k);
        return sum / (n - 1);
    };
    const double var = moment(2);
    switch (s) {
    case StackStat::Variance: return encoded(var);
    case StackStat::StandardDeviation: return encoded(std::sqrt(var));
    case StackStat::Skewness: return encoded(moment(3) / (var * std::sqrt(var)));
    case StackStat::Kurtosis: return encoded(moment(4) / (var * var));
    default: return 0;
    }
}

std::vector<uint8_t> stackCombine(const std::vector<std::vector<uint8_t>>& frames, size_t pixels, StackStat stat)
{
    std::vector<uint8_t> out(pixels * 4, 0);
    constexpr size_t kChunk = 4096;
    parallelFor((pixels + kChunk - 1) / kChunk, [&](size_t chunk) {
        std::array<std::vector<float>, 3> samples;
        for (auto& s : samples) s.reserve(frames.size());
        const size_t end = std::min(pixels, (chunk + 1) * kChunk);
        for (size_t i = chunk * kChunk; i < end; ++i) {
            for (auto& s : samples) s.clear();
            for (const auto& f : frames) {
                if (f.size() < (i + 1) * 4) continue;
                const uint8_t a = f[i * 4 + 3];
                if (a == 0) continue; // seuls les échantillons visibles comptent
                for (int c = 0; c < 3; ++c) samples[static_cast<size_t>(c)].push_back(std::min(1.0f, f[i * 4 + static_cast<size_t>(c)] / static_cast<float>(a)));
            }
            if (samples[0].empty()) continue;
            for (int c = 0; c < 3; ++c)
                out[i * 4 + static_cast<size_t>(c)] = static_cast<uint8_t>(std::lround(std::clamp(stackValue(samples[static_cast<size_t>(c)], stat), 0.0f, 1.0f) * 255.0f));
            out[i * 4 + 3] = 255;
        }
    });
    return out;
}

std::vector<float> stackCombine(const std::vector<std::vector<float>>& frames, size_t pixels, StackStat stat, bool real)
{
    std::vector<float> out(pixels * 4, 0.f);
    constexpr size_t kChunk = 4096;
    parallelFor((pixels + kChunk - 1) / kChunk, [&](size_t chunk) {
        std::array<std::vector<float>, 3> samples;
        for (auto& s : samples) s.reserve(frames.size());
        const size_t end = std::min(pixels, (chunk + 1) * kChunk);
        for (size_t i = chunk * kChunk; i < end; ++i) {
            for (auto& s : samples) s.clear();
            for (const auto& f : frames)
                if (f[i * 4 + 3] > 0)
                    for (size_t c = 0; c < 3; ++c) samples[c].push_back(f[i * 4 + c]);
            if (samples[0].empty()) continue;
            for (size_t c = 0; c < 3; ++c) out[i * 4 + c] = stackValue(samples[c], stat, real);
            out[i * 4 + 3] = 1;
        }
    });
    return out;
}

} // namespace img

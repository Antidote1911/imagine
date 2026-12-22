#include "responsecurve.h"

#include <algorithm>
#include <cmath>

namespace img {

ResponseCurve::ResponseCurve(std::span<const std::pair<float, float>> points)
{
    std::vector<std::pair<float, float>> pts;
    for (const auto& [x, y] : points)
        if (std::isfinite(x) && std::isfinite(y)) pts.emplace_back(std::clamp(x, 0.f, 1.f), std::clamp(y, 0.f, 1.f));
    std::stable_sort(pts.begin(), pts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    // Même entrée : la sortie du dernier point
    std::vector<std::pair<float, float>> kept;
    for (const auto& p : pts) {
        if (!kept.empty() && std::abs(p.first - kept.back().first) < 1e-6f) kept.back().second = p.second;
        else kept.push_back(p);
    }
    if (kept.size() > kMaxPoints) kept.resize(kMaxPoints);
    const size_t n = kept.size();
    if (n < 2) return;
    n_ = static_cast<uint8_t>(n);
    xs_.fill(0), ys_.fill(0), ms_.fill(0);
    for (size_t k = 0; k < n; ++k) {
        xs_[k] = kept[k].first;
        ys_[k] = k ? std::max(kept[k].second, ys_[k - 1]) : kept[k].second; // la sortie ne redescend jamais
    }
    // Pentes de Fritsch et Carlson : moyenne des sécantes, nulle sur un palier, limitée pour que la cubique ne dépasse pas
    std::array<float, kMaxPoints> d{};
    for (size_t k = 0; k + 1 < n; ++k) d[k] = (ys_[k + 1] - ys_[k]) / (xs_[k + 1] - xs_[k]);
    ms_[0] = d[0];
    ms_[n - 1] = d[n - 2];
    for (size_t k = 1; k + 1 < n; ++k) ms_[k] = d[k - 1] * d[k] <= 0 ? 0 : (d[k - 1] + d[k]) / 2;
    for (size_t k = 0; k + 1 < n; ++k) {
        if (d[k] == 0) {
            ms_[k] = ms_[k + 1] = 0;
            continue;
        }
        const float a = ms_[k] / d[k], b = ms_[k + 1] / d[k], s = a * a + b * b;
        if (s > 9) {
            const float t = 3 / std::sqrt(s);
            ms_[k] = t * a * d[k];
            ms_[k + 1] = t * b * d[k];
        }
    }
}

float ResponseCurve::eval(float x) const
{
    x = std::isnan(x) ? 0.f : std::clamp(x, 0.f, 1.f);
    if (linear()) return x;
    const size_t n = n_;
    if (x <= xs_[0]) return ys_[0];
    if (x >= xs_[n - 1]) return ys_[n - 1];
    const auto k = static_cast<size_t>(std::upper_bound(xs_.begin(), xs_.begin() + static_cast<std::ptrdiff_t>(n), x) - xs_.begin()) - 1;
    const float h = xs_[k + 1] - xs_[k], t = (x - xs_[k]) / h, t2 = t * t, t3 = t2 * t;
    const float y = (2 * t3 - 3 * t2 + 1) * ys_[k] + (t3 - 2 * t2 + t) * h * ms_[k] + (-2 * t3 + 3 * t2) * ys_[k + 1] + (t3 - t2) * h * ms_[k + 1];
    return std::clamp(y, ys_[k], ys_[k + 1]);
}

std::vector<std::pair<float, float>> ResponseCurve::points() const
{
    std::vector<std::pair<float, float>> out;
    for (size_t k = 0; k < n_; ++k) out.emplace_back(xs_[k], ys_[k]);
    return out;
}

} // namespace img

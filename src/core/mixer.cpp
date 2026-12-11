#include "mixer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace img {

namespace {

constexpr float kSupplyAt1Percent = 390.0f;
constexpr float kSupplyExponent = 0.2357f;
constexpr float kDryStep = 0.45f;
constexpr float kDryFade = 170.0f;

float coverage(float dx, float dy, float radius, float hardness)
{
    const float d = std::hypot(dx, dy);
    if (d >= radius + 0.5f) return 0;
    const float edge = std::clamp(radius + 0.5f - d, 0.0f, 1.0f);
    const float inner = radius * std::clamp(hardness, 0.0f, 1.0f);
    if (d <= inner || radius - inner < 1e-3f) return edge;
    const float t = std::clamp((d - inner) / (radius - inner), 0.0f, 1.0f);
    return edge * (1 - t * t * (3 - 2 * t));
}

// Pixel prémultiplié 8 bits → RVBA droit 0..1
std::array<float, 4> straight(const uint8_t* p)
{
    const float a = p[3] / 255.0f;
    if (a <= 0) return {0, 0, 0, 0};
    return {p[0] / 255.0f / a, p[1] / 255.0f / a, p[2] / 255.0f / a, a};
}

void store(uint8_t* p, const std::array<float, 4>& c)
{
    const float a = std::clamp(c[3], 0.0f, 1.0f);
    for (int k = 0; k < 3; ++k) p[k] = static_cast<uint8_t>(std::lround(std::clamp(c[k], 0.0f, 1.0f) * a * 255));
    p[3] = static_cast<uint8_t>(std::lround(a * 255));
}

// Source sur destination, en RVBA droit ; transparence verrouillée : seule la couleur bouge
void over(std::array<float, 4>& dst, const std::array<float, 4>& src, float k, bool lock)
{
    const float da = dst[3], sa = src[3] * k;
    if (sa <= 0) return;
    if (lock) {
        for (int c = 0; c < 3; ++c) dst[c] += (src[c] - dst[c]) * sa;
        return;
    }
    const float oa = sa + da * (1 - sa);
    if (oa > 0)
        for (int c = 0; c < 3; ++c) dst[c] = (src[c] * sa + dst[c] * da * (1 - sa)) / oa;
    dst[3] = oa;
}

} // namespace

float mixerSupplyLength(float load)
{
    if (load >= 1) return std::numeric_limits<float>::infinity();
    return kSupplyAt1Percent * std::pow(std::max(load * 100.0f, 1.0f), kSupplyExponent);
}

float mixerSupplyLeft(float load, float travelled)
{
    const float length = mixerSupplyLength(load);
    return travelled < length ? 1.0f : kDryStep * std::exp(-(travelled - length) / kDryFade);
}

MixerStroke::MixerStroke(Plane& target, const Plane* sample, float size, float hardness, float spacing, MixerSettings m, MixerState& state, Rect bounds,
                         const Mask& selection, bool lockTransparency)
    : target_(target), sample_(sample), size_(std::max(size, 1.0f)), hardness_(hardness), spacing_(std::max(spacing * std::max(size, 1.0f), 0.5f)),
      m_(m), state_(state), bounds_(bounds), selection_(selection), lock_(lockTransparency)
{
}

Rect MixerStroke::begin(float x, float y)
{
    lastX_ = x;
    lastY_ = y;
    carry_ = 0;
    travelled_ = 0;
    hasLast_ = false;
    return dab(x, y);
}

Rect MixerStroke::lineTo(float x, float y)
{
    const float dx = x - lastX_, dy = y - lastY_;
    const float len = std::hypot(dx, dy);
    if (len < 1e-6f) return {};
    Rect changed{};
    float consumed = 0;
    while (carry_ + (len - consumed) >= spacing_) {
        consumed += spacing_ - carry_;
        if (consumed > len) break;
        changed = changed.united(dab(lastX_ + dx * consumed / len, lastY_ + dy * consumed / len));
        carry_ = 0;
    }
    carry_ += len - consumed;
    lastX_ = x;
    lastY_ = y;
    return changed;
}

Rect MixerStroke::dab(float x, float y)
{
    const float radius = size_ / 2;
    const int x0 = static_cast<int>(std::floor(x - radius - 1)), y0 = static_cast<int>(std::floor(y - radius - 1));
    const int x1 = static_cast<int>(std::ceil(x + radius + 1)), y1 = static_cast<int>(std::ceil(y + radius + 1));
    const Rect area = Rect{x0, y0, x1 - x0, y1 - y0}.intersected(bounds_);

    // Réserve : elle s'épuise avec la distance parcourue (Charge)
    const float before = hasLast_ ? travelled_ : 0.0f;
    const float step = hasLast_ ? std::hypot(x - dabX_, y - dabY_) : 0.0f;
    const float after = before + (std::isfinite(step) ? step : 0.0f);
    const float wet = std::clamp(m_.wet, 0.0f, 1.0f), mix = std::clamp(m_.mix, 0.0f, 1.0f), flow = std::clamp(m_.flow, 0.0f, 1.0f);
    const float load = std::clamp(m_.load, 0.0f, 1.0f);
    float amount = state_.reservoir ? std::clamp(state_.amount, 0.0f, 1.0f) : 0.0f;
    const float left = mixerSupplyLeft(load, before);
    amount = left > 0 ? amount * mixerSupplyLeft(load, after) / left : 0.0f;
    travelled_ = after;
    dabX_ = x;
    dabY_ = y;
    hasLast_ = true;
    state_.amount = amount;
    if (area.empty()) return {};

    const Rect local = area.translated(-target_.x, -target_.y);
    std::vector<uint8_t> buf(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4);
    target_.pixels.readRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);

    // Humidité : la couleur moyenne sous la forme, pondérée par sa couverture et son alpha, est ramassée
    if (wet > 0) {
        float acc[3] = {0, 0, 0}, wsum = 0, asum = 0;
        for (int py = area.y; py < area.bottom(); ++py)
            for (int px = area.x; px < area.right(); ++px) {
                const float w = coverage(px + 0.5f - x, py + 0.5f - y, radius, hardness_);
                if (w <= 0) continue;
                std::array<float, 4> c;
                if (sample_) {
                    const Rgba8 p = sample_->pixelAt(px, py);
                    const uint8_t raw[4] = {p.r, p.g, p.b, p.a};
                    c = straight(raw);
                } else {
                    c = straight(&buf[(static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w) + static_cast<size_t>(px - area.x)) * 4]);
                }
                for (int k = 0; k < 3; ++k) acc[k] += c[k] * w * c[3];
                wsum += w;
                asum += w * c[3];
            }
        if (asum > 1e-6f) {
            const float ca = asum / std::max(wsum, 1e-6f);
            const std::array<float, 4> canvas{acc[0] / asum, acc[1] / asum, acc[2] / asum, 1};
            if (!state_.pickup) {
                state_.pickup = canvas;
            } else {
                for (int k = 0; k < 4; ++k) (*state_.pickup)[k] += (canvas[k] - (*state_.pickup)[k]) * kMixerPickupRate * wet * ca;
            }
        }
    }
    // Ce qui est déposé : la réserve et la couleur ramassée, dans la proportion du Mélange
    const bool res = state_.reservoir.has_value(), pick = state_.pickup.has_value();
    const float wr = !res ? 0.0f : !pick ? amount : amount * (1 - mix * wet);
    const float wp = pick ? mix * wet : 0.0f;
    const float total = wr + wp;
    if (total <= 1e-6f) return {};
    std::array<float, 4> paint{};
    for (int k = 0; k < 3; ++k) paint[k] = ((res ? (*state_.reservoir)[k] : 0.0f) * wr + (pick ? (*state_.pickup)[k] : 0.0f) * wp) / total;
    paint[3] = 1;
    const float dep = std::min(total, 1.0f) * flow;
    bool wrote = false;
    for (int py = area.y; py < area.bottom(); ++py)
        for (int px = area.x; px < area.right(); ++px) {
            float k = coverage(px + 0.5f - x, py + 0.5f - y, radius, hardness_) * dep;
            if (k <= 0) continue;
            if (!selection_.empty()) k *= selection_.at(px, py) / 255.0f;
            if (k <= 0) continue;
            uint8_t* p = &buf[(static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w) + static_cast<size_t>(px - area.x)) * 4];
            std::array<float, 4> d = straight(p);
            if (lock_ && d[3] <= 0) continue;
            over(d, paint, k, lock_);
            store(p, d);
            wrote = true;
        }
    if (!wrote) return {};
    target_.pixels.writeRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    return area;
}

} // namespace img

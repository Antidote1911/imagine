#include "mixer.h"

#include "brush.h"
#include "paintnative.h"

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

bool MixerState::sample(const std::function<std::array<float, 4>(int, int)>& read, float x, float y, float size, float hardness, bool solid,
                        std::array<float, 4> foreground, bool loadAfter)
{
    if (solid) {
        std::array<float, 4> c = read(static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)));
        if (c[3] <= 0) return false;
        c[3] = 1;
        load(c);
        sampledOver = color = foreground;
        return true;
    }
    const float radius = std::max(size, 1.0f) / 2;
    const RoundTip shape(x, y, radius, hardness);
    std::vector<std::array<float, 4>> image;
    image.reserve(4096);
    std::array<float, 4> mean{};
    for (int row = 0; row < 64; ++row)
        for (int col = 0; col < 64; ++col) {
            const int px = static_cast<int>(std::floor(x + ((static_cast<float>(col) + 0.5f) / 32 - 1) * radius));
            const int py = static_cast<int>(std::floor(y + ((static_cast<float>(row) + 0.5f) / 32 - 1) * radius));
            std::array<float, 4> c = read(px, py);
            c[3] *= std::clamp(shape.at(px, py), 0.0f, 1.0f);
            for (int k = 0; k < 3; ++k) mean[k] += c[k] * c[3];
            mean[3] += c[3];
            image.push_back(c);
        }
    if (mean[3] <= 0) {
        if (!loadAfter) return false;
        clean();
        tip = std::move(image);
        color = foreground;
        return true;
    }
    for (int k = 0; k < 3; ++k) mean[k] /= mean[3];
    mean[3] = 1;
    load(mean);
    tip = std::move(image);
    pickup.reset();
    color = foreground;
    return true;
}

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
    const RoundTip tip(x, y, radius, hardness_);
    const Rect area = tip.box().intersected(bounds_);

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
    if (const std::shared_ptr<const DocumentColor> c = target_.pixels.color()) return dabExact(*c, x, y, area, amount);

    const Rect local = area.translated(-target_.x, -target_.y);
    std::vector<uint8_t> buf(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4);
    target_.pixels.readRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);

    // Humidité : la couleur moyenne sous la forme, pondérée par sa couverture et son alpha, est ramassée
    if (wet > 0) {
        float acc[3] = {0, 0, 0}, wsum = 0, asum = 0;
        for (int py = area.y; py < area.bottom(); ++py)
            for (int px = area.x; px < area.right(); ++px) {
                const float w = mixerPickupWeight(tip.at(px, py));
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
                for (int k = 0; k < 4; ++k) (*state_.pickup)[k] += (canvas[k] - (*state_.pickup)[k]) * mixerPickupStep(wet, mix) * ca;
            }
        }
    }
    // Ce qui est déposé : la réserve et la couleur ramassée, dans la proportion du Mélange ; la force du tampon et le poids
    // de la charge dans sa couleur sont distincts (PhotoCraft #11942)
    const bool res = state_.reservoir.has_value(), pick = state_.pickup.has_value();
    const float loadStrength = !res ? 0.0f : !pick ? amount : amount * (1 - mix * wet);
    const float wr = !res ? 0.0f : !pick ? amount : mixerLoadWeight(amount, wet, mix);
    const float wp = pick ? mix * wet : 0.0f;
    const float total = wr + wp, strength = loadStrength + wp;
    if (total <= 1e-6f || strength <= 1e-6f) return {};
    std::array<float, 4> paint{};
    for (int k = 0; k < 3; ++k) paint[k] = ((res ? (*state_.reservoir)[k] : 0.0f) * wr + (pick ? (*state_.pickup)[k] : 0.0f) * wp) / total;
    paint[3] = 1;
    const float dep = std::min(strength, 1.0f) * flow;
    if (dep <= 0) return {};
    bool wrote = false;
    for (int py = area.y; py < area.bottom(); ++py)
        for (int px = area.x; px < area.right(); ++px) {
            float k = tip.at(px, py) * dep;
            if (k <= 0) continue;
            if (!selection_.empty()) k *= selection_.at(px, py) / 255.0f;
            if (k <= 0) continue;
            uint8_t* p = &buf[(static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w) + static_cast<size_t>(px - area.x)) * 4];
            std::array<float, 4> d = straight(p);
            if (lock_ && d[3] <= 0) continue;
            if (!state_.tip.empty()) {
                // Charge prise sur l'image : chaque pixel dépose la case de la forme qui tombe sur lui
                const float u = (static_cast<float>(px) + 0.5f - x) / radius, v = (static_cast<float>(py) + 0.5f - y) / std::max(radius, 0.5f);
                std::array<float, 4> cell{};
                if (u >= -1 && u < 1 && v >= -1 && v < 1) cell = state_.tip[static_cast<size_t>((v + 1) * 32) * 64 + static_cast<size_t>((u + 1) * 32)];
                const float here = wr * cell[3], sum = here + wp, local = loadStrength * cell[3] + wp;
                if (sum <= 1e-6f || local <= 1e-6f) continue;
                for (int c = 0; c < 3; ++c) paint[c] = (cell[c] * here + (pick ? (*state_.pickup)[c] : 0.0f) * wp) / sum;
                k *= std::min(local, 1.0f) * flow / dep;
            }
            over(d, paint, k, lock_);
            store(p, d);
            wrote = true;
        }
    if (!wrote) return {};
    target_.pixels.writeRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    return area;
}

Rect MixerStroke::dabExact(const DocumentColor& c, float x, float y, Rect area, float amount)
{
    const auto n = static_cast<size_t>(c.format.channels()), a = n - 1;
    const float radius = size_ / 2;
    const RoundTip tip(x, y, radius, hardness_);
    const float wet = std::clamp(m_.wet, 0.0f, 1.0f), mix = std::clamp(m_.mix, 0.0f, 1.0f), flow = std::clamp(m_.flow, 0.0f, 1.0f);
    const auto count = static_cast<size_t>(area.w) * static_cast<size_t>(area.h);
    const Rect local = area.translated(-target_.x, -target_.y);
    std::vector<float> buf(count * n), shape(count);
    readNative(target_.pixels, c, local, buf.data());
    for (size_t i = 0; i < count; ++i) shape[i] = tip.at(area.x + static_cast<int>(i) % area.w, area.y + static_cast<int>(i) / area.w);
    // L'état de la forme garde des couleurs en RVB du document (lumière linéaire en 32 bits)
    const auto native = [&](const std::array<float, 4>& v) { return PaintColor::of(c, {v[0], v[1], v[2], 1.0f}).native; };
    std::optional<std::array<float, 5>> pickup;
    if (state_.pickup) pickup = native(*state_.pickup);

    if (wet > 0) {
        std::vector<float> seen;
        if (sample_) {
            seen.resize(count * n);
            readNative(sample_->pixels, c, area.translated(-sample_->x, -sample_->y), seen.data());
        }
        const std::vector<float>& from = sample_ ? seen : buf;
        std::array<float, 5> acc{};
        float wsum = 0, asum = 0;
        for (size_t i = 0; i < count; ++i) {
            const float w = mixerPickupWeight(shape[i]);
            if (w <= 0) continue;
            const float* p = &from[i * n];
            for (size_t k = 0; k < a; ++k) acc[k] += p[k] * w * p[a];
            wsum += w;
            asum += w * p[a];
        }
        if (asum > 1e-6f) {
            for (size_t k = 0; k < a; ++k) acc[k] /= asum;
            acc[a] = 1;
            if (!pickup) pickup = acc;
            else
                for (size_t k = 0; k < n; ++k) (*pickup)[k] += (acc[k] - (*pickup)[k]) * mixerPickupStep(wet, mix) * asum / std::max(wsum, 1e-6f);
            state_.pickup = pixelToRgba(c.format, pickup->data(), c.cmyk.get());
        }
    }
    const bool res = state_.reservoir.has_value();
    const float loadStrength = !res ? 0.0f : !pickup ? amount : amount * (1 - mix * wet);
    const float wr = !res ? 0.0f : !pickup ? amount : mixerLoadWeight(amount, wet, mix);
    const float wp = pickup ? mix * wet : 0.0f;
    if (wr + wp <= 1e-6f || loadStrength + wp <= 1e-6f || flow <= 0) return {};
    const std::array<float, 5> loaded = res ? native(*state_.reservoir) : std::array<float, 5>{};
    const PixelFormat f = c.format;
    bool wrote = false;
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
            std::optional<NativeTileWriter> writer;
            for (int ly = part.y; ly < part.bottom(); ++ly)
                for (int lx = part.x; lx < part.right(); ++lx) {
                    const size_t i = static_cast<size_t>(ly - local.y) * static_cast<size_t>(area.w) + static_cast<size_t>(lx - local.x);
                    if (shape[i] <= 0) continue;
                    const int px = lx + target_.x, py = ly + target_.y;
                    float* p = &buf[i * n];
                    if (lock_ && p[a] <= 0) continue;
                    float here = wr, strength = loadStrength;
                    std::array<float, 5> paint = loaded;
                    if (!state_.tip.empty()) {
                        // Charge prise sur l'image : chaque pixel dépose la case de la forme qui tombe sur lui
                        const float u = (static_cast<float>(px) + 0.5f - x) / radius, v = (static_cast<float>(py) + 0.5f - y) / std::max(radius, 0.5f);
                        std::array<float, 4> cell{};
                        if (u >= -1 && u < 1 && v >= -1 && v < 1) cell = state_.tip[static_cast<size_t>((v + 1) * 32) * 64 + static_cast<size_t>((u + 1) * 32)];
                        here = wr * cell[3];
                        strength = loadStrength * cell[3];
                        paint = native(cell);
                    }
                    const float sum = here + wp, local = strength + wp;
                    if (sum <= 1e-6f || local <= 1e-6f) continue;
                    for (size_t k = 0; k < a; ++k) paint[k] = (paint[k] * here + (pickup ? (*pickup)[k] : 0.0f) * wp) / sum;
                    float k = shape[i] * std::min(local, 1.0f) * flow;
                    if (!selection_.empty()) k *= static_cast<float>(selection_.at(px, py)) / 255.0f;
                    if (k <= 0) continue;
                    const float under = lock_ ? 1 - k : p[a] * (1 - k), all = lock_ ? 1.0f : k + under;
                    for (size_t q = 0; q < a; ++q) {
                        p[q] = (paint[q] * k + p[q] * under) / all;
                        if (f.sample != SampleType::F32) p[q] = std::clamp(p[q], 0.0f, 1.0f);
                    }
                    if (!lock_) p[a] = all;
                    if (!writer) writer.emplace(target_.pixels, c, tx, ty);
                    writer->set(lx - tx * kTile, ly - ty * kTile, p);
                    wrote = true;
                }
        }
    return wrote ? area : Rect{};
}

} // namespace img

#include "mixer.h"

#include "brush.h"
#include "brushtexture.h"
#include "paintnative.h"
#include "parallel.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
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

// Le pinceau tel que le mélangeur s'en sert
BrushSettings mixing(BrushSettings b)
{
    b.size = std::max(b.size, 1.0f);
    b.opacity = 1;
    b.pressureOpacity = b.wetEdges = b.noise = b.aliased = b.square = false;
    b.dualBrush.enabled = b.colorDynamics.enabled = false;
    b.mode = BlendMode::Normal;
    if (!b.texture.eachTip) b.texture.enabled = false; // le mélange avance tampon par tampon : pas de texture de tout le trait
    return b;
}

std::shared_ptr<const TextureImage> tipTexture(const BrushSettings& b)
{
    if (!b.texture.enabled) return nullptr;
    const BrushTexture& t = b.texture;
    auto image = std::make_shared<const TextureImage>(t.pattern, t.scale, t.brightness, t.contrast, t.invert);
    return image->empty() ? nullptr : image;
}

// Couverture d'un tampon : pointe ronde ou échantillonnée, Texture à chaque pointe, flux
class Footprint {
public:
    Footprint(const BrushSettings& b, const BrushStroke::Dab& d, const TextureImage* texture)
        : round_(d.x, d.y, d.radius, b.hardness, d.angle, d.roundness, false, d.projection), texture_(texture), mode_(b.texture.mode), depth_(d.depth), flow_(d.flow),
          plain_(b.tip || b.hardness >= 1)
    {
        if (b.tip) bitmap_.emplace(*b.tip, d.x, d.y, d.radius, d.roundness, TipFrame(d.angle, d.flipX, d.flipY, d.projection), false);
    }
    Rect box() const { return bitmap_ ? bitmap_->box() : round_.box(); }
    float at(int x, int y) const
    {
        const float a = bitmap_ ? bitmap_->at(x, y) : round_.at(x, y);
        return (texture_ ? textureCombine(mode_, a, texture_->at(x, y), depth_, plain_) : a) * flow_;
    }

private:
    RoundTip round_;
    std::optional<SampledTip> bitmap_;
    const TextureImage* texture_;
    MaskMode mode_;
    float depth_, flow_;
    bool plain_;
};

// Les lignes d'un tampon, par bandes : réparties sur les cœurs quand il est grand (à 1 024 px, le calcul sur un seul cœur
// prenait 70 ms), en suite sinon, où lancer des fils coûterait plus que le calcul
constexpr int kBand = 16;
template <class F> void forRows(Rect area, F fn)
{
    const auto band = [&](size_t i) {
        const int from = area.y + static_cast<int>(i) * kBand;
        for (int y = from; y < std::min(from + kBand, area.bottom()); ++y) fn(y);
    };
    const auto bands = static_cast<size_t>((area.h + kBand - 1) / kBand);
    if (static_cast<int64_t>(area.w) * area.h >= 40000) parallelFor(bands, band);
    else
        for (size_t i = 0; i < bands; ++i) band(i);
}

// Valeurs exactes d'une zone, lues par bandes de tuiles
void readBands(const TileBuffer& from, const DocumentColor& c, Rect local, float* out)
{
    const int first = floorDiv(local.y, kTile), last = floorDiv(local.bottom() - 1, kTile);
    const auto stride = static_cast<size_t>(local.w) * static_cast<size_t>(c.format.channels());
    const auto band = [&](size_t i) {
        const Rect part = local.intersected({local.x, (first + static_cast<int>(i)) * kTile, local.w, kTile});
        readNative(from, c, part, out + static_cast<size_t>(part.y - local.y) * stride);
    };
    const auto bands = static_cast<size_t>(last - first + 1);
    if (static_cast<int64_t>(local.w) * local.h >= 40000) parallelFor(bands, band);
    else
        for (size_t i = 0; i < bands; ++i) band(i);
}

// Couleur ramassée : une somme par ligne, réunies dans l'ordre, pour un résultat qui ne dépend pas du nombre de cœurs
struct Pickup {
    std::array<float, 5> color{}; // pondérée par la couverture et l'alpha
    float weight = 0, alpha = 0;
    void add(const Pickup& p)
    {
        for (size_t k = 0; k < color.size(); ++k) color[k] += p.color[k];
        weight += p.weight;
        alpha += p.alpha;
    }
};
template <class F> Pickup pickUp(Rect area, F row)
{
    std::vector<Pickup> rows(static_cast<size_t>(area.h));
    forRows(area, [&](int y) { row(y, rows[static_cast<size_t>(y - area.y)]); });
    Pickup sum;
    for (const Pickup& p : rows) sum.add(p);
    return sum;
}

} // namespace

bool MixerState::sample(const std::function<std::array<float, 4>(int, int)>& read, float x, float y, const BrushSettings& brush, bool solid,
                        std::array<float, 4> foreground, bool loadAfter, float pressure, PenPose pen)
{
    if (solid) {
        std::array<float, 4> c = read(static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)));
        if (c[3] <= 0) return false;
        c[3] = 1;
        load(c);
        sampledOver = color = foreground;
        return true;
    }
    BrushSettings b = mixing(brush);
    b.flow = 1;
    Plane none;
    BrushStroke generator(none, b, Rgba8{}, false, {});
    applyPose(b, pressure, pen);
    generator.setPen(pen);
    const auto dabs = generator.nextDabs(x, y, pressure);
    if (dabs.empty()) return false;
    const BrushStroke::Dab d = dabs.front();
    const std::shared_ptr<const TextureImage> texture = tipTexture(b);
    const Footprint shape(b, d, texture.get());
    const float cs = std::cos(d.angle), sn = std::sin(d.angle), minor = std::max(d.radius * d.roundness, 0.5f);
    std::vector<std::array<float, 4>> image;
    image.reserve(4096);
    std::array<float, 4> mean{};
    for (int row = 0; row < 64; ++row)
        for (int col = 0; col < 64; ++col) {
            // De la case de la forme au pixel : l'inverse de TipFrame
            const float u = ((static_cast<float>(col) + 0.5f) / 32 - 1) * d.radius * (d.flipX ? -1.0f : 1.0f);
            const float v = ((static_cast<float>(row) + 0.5f) / 32 - 1) * minor * (d.flipY ? -1.0f : 1.0f);
            float dx = u * cs + v * sn, dy = v * cs - u * sn;
            if (d.projection.scale < 0.999f) {
                const float ax = std::cos(d.projection.angle), ay = std::sin(d.projection.angle);
                const float along = (dx * ax - dy * ay) * (std::max(d.projection.scale, 0.05f) - 1);
                dx += along * ax;
                dy -= along * ay;
            }
            const int px = static_cast<int>(std::floor(d.x + dx)), py = static_cast<int>(std::floor(d.y + dy));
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

MixerStroke::MixerStroke(Plane& target, const Plane* sample, const BrushSettings& brush, MixerSettings m, MixerState& state, Rect bounds,
                         const Mask& selection, bool lockTransparency)
    : target_(target), sample_(sample), m_(m), state_(state), bounds_(bounds), selection_(selection), lock_(lockTransparency), brush_(mixing(brush)),
      dabs_(target, brush_, Rgba8{}, false, bounds), texture_(tipTexture(brush_))
{
}

Rect MixerStroke::begin(float x, float y, float pressure, PenPose pen)
{
    applyPose(brush_, pressure, pen);
    dabs_.setPen(pen);
    pen_ = pen;
    lastX_ = x;
    lastY_ = y;
    lastP_ = pressure;
    carry_ = 0;
    travelled_ = 0;
    hasLast_ = false;
    return step(x, y, pressure);
}

Rect MixerStroke::lineTo(float x, float y, float pressure, PenPose pen)
{
    applyPose(brush_, pressure, pen);
    const float dx = x - lastX_, dy = y - lastY_;
    const float len = std::hypot(dx, dy);
    Rect changed{};
    if (len >= 1e-6f) {
        dabs_.setDirection(dx, dy);
        float consumed = 0;
        while (carry_ + (len - consumed) >= spacing_) {
            consumed += spacing_ - carry_;
            if (consumed > len) break;
            const float t = consumed / len;
            dabs_.setPen(pen_.toward(pen, t));
            changed = changed.united(step(lastX_ + dx * consumed / len, lastY_ + dy * consumed / len, lastP_ + (pressure - lastP_) * t));
            carry_ = 0;
        }
        carry_ += len - consumed;
        lastX_ = x;
        lastY_ = y;
    }
    lastP_ = pressure;
    pen_ = pen;
    dabs_.setPen(pen);
    return changed;
}

Rect MixerStroke::advanceTime(double ms)
{
    const double dt = ms - time_;
    time_ = std::max(time_, ms);
    if (!brush_.buildUp || !(dt > 0) || !std::isfinite(dt)) return {};
    const double iv = 1000.0 / std::max(0.1, static_cast<double>(brush_.buildUpRate));
    if (dt > iv * 512) {
        // Une longue attente ne rejoue pas tout son retard
        timeAcc_ = 0;
        return step(lastX_, lastY_, lastP_);
    }
    Rect changed{};
    for (timeAcc_ += dt; timeAcc_ >= iv; timeAcc_ -= iv) changed = changed.united(step(lastX_, lastY_, lastP_));
    return changed;
}

Rect MixerStroke::step(float x, float y, float pressure)
{
    spacing_ = dabs_.stepFor(pressure);
    Rect changed{};
    for (const Dab& d : dabs_.nextDabs(x, y, pressure)) changed = changed.united(dab(d));
    return changed;
}

std::array<float, 4> MixerStroke::loadAt(const Dab& d, const TipFrame& frame, int x, int y) const
{
    float u, v;
    frame.map(static_cast<float>(x) + 0.5f - d.x, static_cast<float>(y) + 0.5f - d.y, u, v);
    u /= std::max(d.radius, 0.01f);
    v /= std::max(d.radius * d.roundness, 0.5f);
    if (!(u >= -1 && u < 1 && v >= -1 && v < 1)) return {};
    return state_.tip[static_cast<size_t>((v + 1) * 32) * 64 + static_cast<size_t>((u + 1) * 32)];
}

Rect MixerStroke::dab(const Dab& d)
{
    const float x = d.x, y = d.y;
    const Footprint tip(brush_, d, texture_.get());
    const Rect area = tip.box().intersected(bounds_);

    // Réserve : elle s'épuise avec la distance parcourue (Charge)
    const float before = hasLast_ ? travelled_ : 0.0f;
    const float step = hasLast_ ? std::hypot(x - dabX_, y - dabY_) : 0.0f;
    const float after = before + (std::isfinite(step) ? step : 0.0f);
    const float wet = std::clamp(m_.wet, 0.0f, 1.0f) * d.wet, mix = std::clamp(m_.mix, 0.0f, 1.0f) * d.mix, flow = std::clamp(m_.flow, 0.0f, 1.0f);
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
    shape_.resize(static_cast<size_t>(area.w) * static_cast<size_t>(area.h));
    forRows(area, [&](int py) {
        float* covered = shape_.data() + static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w);
        for (int px = area.x; px < area.right(); ++px) *covered++ = tip.at(px, py);
    });
    if (const std::shared_ptr<const DocumentColor> c = target_.pixels.color()) return dabExact(*c, d, area, amount);
    const auto cell = [&area](int px, int py) { return static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w) + static_cast<size_t>(px - area.x); };
    const TipFrame frame(d.angle, d.flipX, d.flipY, d.projection);

    const Rect local = area.translated(-target_.x, -target_.y);
    std::vector<uint8_t> buf(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4);
    target_.pixels.readRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);

    // Humidité : la couleur moyenne sous la forme, pondérée par sa couverture et son alpha, est ramassée
    if (wet > 0) {
        const Pickup got = pickUp(area, [&](int py, Pickup& row) {
            for (int px = area.x; px < area.right(); ++px) {
                const float w = mixerPickupWeight(shape_[cell(px, py)]);
                if (w <= 0) continue;
                std::array<float, 4> c;
                if (sample_) {
                    const Rgba8 p = sample_->pixelAt(px, py);
                    const uint8_t raw[4] = {p.r, p.g, p.b, p.a};
                    c = straight(raw);
                } else {
                    c = straight(&buf[cell(px, py) * 4]);
                }
                for (size_t k = 0; k < 3; ++k) row.color[k] += c[k] * w * c[3];
                row.weight += w;
                row.alpha += w * c[3];
            }
        });
        const auto& acc = got.color;
        const float wsum = got.weight, asum = got.alpha;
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
    std::atomic<bool> wrote = false;
    forRows(area, [&](int py) {
        std::array<float, 4> laid = paint;
        bool any = false;
        for (int px = area.x; px < area.right(); ++px) {
            float k = shape_[cell(px, py)] * dep;
            if (k <= 0) continue;
            if (!selection_.empty()) k *= selection_.at(px, py) / 255.0f;
            if (k <= 0) continue;
            uint8_t* p = &buf[cell(px, py) * 4];
            std::array<float, 4> under = straight(p);
            if (lock_ && under[3] <= 0) continue;
            if (!state_.tip.empty()) {
                // Charge prise sur l'image : chaque pixel dépose la case de la forme qui tombe sur lui
                const std::array<float, 4> loaded = loadAt(d, frame, px, py);
                const float here = wr * loaded[3], sum = here + wp, local = loadStrength * loaded[3] + wp;
                if (sum <= 1e-6f || local <= 1e-6f) continue;
                for (int c = 0; c < 3; ++c) laid[c] = (loaded[c] * here + (pick ? (*state_.pickup)[c] : 0.0f) * wp) / sum;
                k *= std::min(local, 1.0f) * flow / dep;
            }
            over(under, laid, k, lock_);
            store(p, under);
            any = true;
        }
        if (any) wrote = true;
    });
    if (!wrote) return {};
    target_.pixels.writeRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    return area;
}

Rect MixerStroke::dabExact(const DocumentColor& c, const Dab& d, Rect area, float amount)
{
    const auto n = static_cast<size_t>(c.format.channels()), a = n - 1;
    const TipFrame frame(d.angle, d.flipX, d.flipY, d.projection);
    const std::vector<float>& shape = shape_;
    const float wet = std::clamp(m_.wet, 0.0f, 1.0f) * d.wet, mix = std::clamp(m_.mix, 0.0f, 1.0f) * d.mix, flow = std::clamp(m_.flow, 0.0f, 1.0f);
    const auto count = static_cast<size_t>(area.w) * static_cast<size_t>(area.h);
    const Rect local = area.translated(-target_.x, -target_.y);
    std::vector<float> buf(count * n);
    readBands(target_.pixels, c, local, buf.data());
    // L'état de la forme garde des couleurs en RVB du document (lumière linéaire en 32 bits)
    const auto native = [&](const std::array<float, 4>& v) { return PaintColor::of(c, {v[0], v[1], v[2], 1.0f}).native; };
    std::optional<std::array<float, 5>> pickup;
    if (state_.pickup) pickup = native(*state_.pickup);

    if (wet > 0) {
        std::vector<float> seen;
        if (sample_) {
            seen.resize(count * n);
            readBands(sample_->pixels, c, area.translated(-sample_->x, -sample_->y), seen.data());
        }
        const std::vector<float>& from = sample_ ? seen : buf;
        const Pickup got = pickUp(area, [&](int py, Pickup& row) {
            const size_t first = static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w);
            for (size_t i = first; i < first + static_cast<size_t>(area.w); ++i) {
                const float w = mixerPickupWeight(shape[i]);
                if (w <= 0) continue;
                const float* p = &from[i * n];
                for (size_t k = 0; k < a; ++k) row.color[k] += p[k] * w * p[a];
                row.weight += w;
                row.alpha += w * p[a];
            }
        });
        std::array<float, 5> acc = got.color;
        const float wsum = got.weight, asum = got.alpha;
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
    // Le calcul d'abord, ligne par ligne, puis l'écriture, tuile par tuile
    std::vector<uint8_t> touched(count);
    forRows(area, [&](int py) {
        const size_t first = static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w);
        for (int px = area.x; px < area.right(); ++px) {
            const size_t i = first + static_cast<size_t>(px - area.x);
            if (shape[i] <= 0) continue;
            float* p = &buf[i * n];
            if (lock_ && p[a] <= 0) continue;
            float here = wr, strength = loadStrength;
            std::array<float, 5> paint = loaded;
            if (!state_.tip.empty()) {
                // Charge prise sur l'image : chaque pixel dépose la case de la forme qui tombe sur lui
                const std::array<float, 4> cell = loadAt(d, frame, px, py);
                here = wr * cell[3];
                strength = loadStrength * cell[3];
                paint = native(cell);
            }
            const float sum = here + wp, laid = strength + wp;
            if (sum <= 1e-6f || laid <= 1e-6f) continue;
            for (size_t k = 0; k < a; ++k) paint[k] = (paint[k] * here + (pickup ? (*pickup)[k] : 0.0f) * wp) / sum;
            float k = shape[i] * std::min(laid, 1.0f) * flow;
            if (!selection_.empty()) k *= static_cast<float>(selection_.at(px, py)) / 255.0f;
            if (k <= 0) continue;
            const float under = lock_ ? 1 - k : p[a] * (1 - k), all = lock_ ? 1.0f : k + under;
            for (size_t q = 0; q < a; ++q) {
                p[q] = (paint[q] * k + p[q] * under) / all;
                if (f.sample != SampleType::F32) p[q] = std::clamp(p[q], 0.0f, 1.0f);
            }
            if (!lock_) p[a] = all;
            touched[i] = 1;
        }
    });
    struct Part {
        NativeTileWriter writer;
        Rect box; // dans le plan
    };
    std::vector<Part> parts;
    const auto at = [&](int lx, int ly) { return static_cast<size_t>(ly - local.y) * static_cast<size_t>(area.w) + static_cast<size_t>(lx - local.x); };
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
            bool any = false;
            for (int ly = part.y; ly < part.bottom() && !any; ++ly) any = std::memchr(&touched[at(part.x, ly)], 1, static_cast<size_t>(part.w)) != nullptr;
            if (any) parts.push_back({NativeTileWriter(target_.pixels, c, tx, ty), part}); // les tuiles se préparent une à une
        }
    const auto write = [&](size_t i) {
        Part& part = parts[i];
        for (int ly = part.box.y; ly < part.box.bottom(); ++ly)
            for (int lx = part.box.x; lx < part.box.right(); ++lx)
                if (const size_t k = at(lx, ly); touched[k]) part.writer.set(lx - floorDiv(lx, kTile) * kTile, ly - floorDiv(ly, kTile) * kTile, &buf[k * n]);
    };
    if (count >= 40000) parallelFor(parts.size(), write);
    else
        for (size_t i = 0; i < parts.size(); ++i) write(i);
    return parts.empty() ? Rect{} : area;
}

} // namespace img

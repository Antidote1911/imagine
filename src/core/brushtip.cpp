#include "brushtip.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace img {

float BrushTip::at(float x, float y) const
{
    // Bilinéaire sur les centres des pixels
    const float fx = x - 0.5f, fy = y - 0.5f;
    const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
    const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
    const auto px = [this](int xx, int yy) -> float {
        if (xx < 0 || yy < 0 || xx >= width || yy >= height) return 0.0f;
        return data[static_cast<size_t>(yy) * static_cast<size_t>(width) + static_cast<size_t>(xx)];
    };
    const float top = px(x0, y0) + (px(x0 + 1, y0) - px(x0, y0)) * tx;
    const float bottom = px(x0, y0 + 1) + (px(x0 + 1, y0 + 1) - px(x0, y0 + 1)) * tx;
    return (top + (bottom - top) * ty) / 65535.0f;
}

bool BrushTip::eightBit() const
{
    return std::all_of(data.begin(), data.end(), [](uint16_t v) { return v % 257 == 0; });
}

std::shared_ptr<BrushTip> BrushTip::from8(int width, int height, const uint8_t* bytes)
{
    auto tip = std::make_shared<BrushTip>();
    tip->width = width;
    tip->height = height;
    tip->data.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    std::transform(bytes, bytes + tip->data.size(), tip->data.begin(), [](uint8_t v) { return static_cast<uint16_t>(v * 257); });
    return tip;
}

std::shared_ptr<const TipMips> BrushTip::mips() const
{
    const std::lock_guard hold(mips_.lock);
    if (!mips_.value) mips_.value = std::make_shared<const TipMips>(*this);
    return mips_.value;
}

TipMips::TipMips(const BrushTip& tip)
{
    if (!tip.valid()) return;
    const uint16_t* from = tip.data.data();
    int w = tip.width, h = tip.height;
    while (w > 1 || h > 1) {
        Level next{(w + 1) / 2, (h + 1) / 2, {}};
        next.data.resize(static_cast<size_t>(next.w) * static_cast<size_t>(next.h));
        for (int y = 0; y < next.h; ++y)
            for (int x = 0; x < next.w; ++x) {
                // Moyenne de deux pixels sur deux, moins au bord
                unsigned sum = 0, count = 0;
                for (int sy = 2 * y; sy < std::min(2 * y + 2, h); ++sy)
                    for (int sx = 2 * x; sx < std::min(2 * x + 2, w); ++sx, ++count) sum += from[static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(sx)];
                next.data[static_cast<size_t>(y) * static_cast<size_t>(next.w) + static_cast<size_t>(x)] = static_cast<uint16_t>((sum + count / 2) / count);
            }
        reduced.push_back(std::move(next));
        from = reduced.back().data.data();
        w = reduced.back().w;
        h = reduced.back().h;
    }
    binary = std::all_of(tip.data.begin(), tip.data.end(), [](uint16_t v) { return v == 0 || v == 65535; });
    if (!binary) return;
    // Un axe : [1, 2, 1] / 4 centré sur les pixels pairs, zéro dehors
    const auto tent = [](int n, int j, auto get) {
        const int c = 2 * j;
        return ((c > 0 ? get(c - 1) : 0.0f) + 2 * get(c) + (c + 1 < n ? get(c + 1) : 0.0f)) / 4;
    };
    half.w = (tip.width + 1) / 2;
    half.h = (tip.height + 1) / 2;
    const auto hw = static_cast<size_t>(half.w), tw = static_cast<size_t>(tip.width);
    std::vector<float> columns(hw * static_cast<size_t>(tip.height));
    for (size_t y = 0; y < static_cast<size_t>(tip.height); ++y)
        for (size_t x = 0; x < hw; ++x)
            columns[y * hw + x] = tent(tip.width, static_cast<int>(x), [&](int i) { return static_cast<float>(tip.data[y * tw + static_cast<size_t>(i)]); });
    half.data.resize(hw * static_cast<size_t>(half.h));
    for (size_t y = 0; y < static_cast<size_t>(half.h); ++y)
        for (size_t x = 0; x < hw; ++x)
            half.data[y * hw + x] = static_cast<uint16_t>(tent(tip.height, static_cast<int>(y), [&](int i) { return columns[static_cast<size_t>(i) * hw + x]; }) + 0.5f);
}

int TipMips::levelFor(const BrushTip& tip, float px) const
{
    const float ratio = std::max(static_cast<float>(std::max(tip.width, tip.height)) / std::max(px, 1.0f), 1.0f);
    return std::min(static_cast<int>(std::floor(std::log2(ratio))), static_cast<int>(reduced.size()));
}

TipFrame::TipFrame(float angle, bool flipX, bool flipY, const TipProjection& projection)
    : cs_(std::cos(angle)), sn_(std::sin(angle)), fx_(flipX ? -1.0f : 1.0f), fy_(flipY ? -1.0f : 1.0f), projected_(projection.active())
{
    if (!projected_) return;
    ax_ = std::cos(projection.angle);
    ay_ = std::sin(projection.angle);
    k_ = 1 / std::max(projection.scale, 0.05f) - 1;
}

SampledTip::SampledTip(const BrushTip& tip, float cx, float cy, float radius, float roundness, const TipFrame& frame, bool measured)
    : frame_(frame), mips_(tip.mips()), data_(tip.data.data()), lw_(tip.width), lh_(tip.height), cx_(cx), cy_(cy), w_(static_cast<float>(tip.width)),
      h_(static_cast<float>(tip.height)), hotX_(w_ / 2), hotY_(h_ / 2), levelX_(1), levelY_(1)
{
    const float side = std::max(w_, h_), ro = std::min(std::max(roundness, 0.5f / radius), 1.0f);
    inverse_ = side / (2 * radius);
    measured = measured && mips_->binary;
    if (measured && std::abs(4 * radius - side) < 1e-3f) {
        const auto hot = [](float s) { return (std::floor(s / 2) + 0.5f) * 0.5f + 0.25f; };
        hotX_ = hot(w_);
        hotY_ = hot(h_);
        inverse_ *= 0.5f;
        data_ = mips_->half.data.data();
        lw_ = mips_->half.w;
        lh_ = mips_->half.h;
        w_ = static_cast<float>(lw_);
        h_ = static_cast<float>(lh_);
    } else {
        if (measured && 2 * radius >= side) {
            hotX_ = std::floor(w_ / 2) + 0.5f;
            hotY_ = std::floor(h_ / 2) + 0.5f;
        }
        if (const int level = mips_->levelFor(tip, 2 * radius * std::max(ro, 0.25f)); level > 0) {
            const TipMips::Level& l = mips_->reduced[static_cast<size_t>(level - 1)];
            data_ = l.data.data();
            lw_ = l.w;
            lh_ = l.h;
            levelX_ = static_cast<float>(lw_) / w_;
            levelY_ = static_cast<float>(lh_) / h_;
        }
    }
    inverseY_ = inverse_ / ro;
    // La boîte de la pointe tournée ; une pointe projetée garde le carré qui la contient à tout angle
    float rx = radius * std::numbers::sqrt2_v<float>, ry = rx;
    if (!frame.projected()) {
        const float u = (std::max(hotX_, w_ - hotX_) + 1) / inverse_, v = (std::max(hotY_, h_ - hotY_) + 1) / inverseY_;
        rx = u * std::abs(frame.cs()) + v * std::abs(frame.sn());
        ry = u * std::abs(frame.sn()) + v * std::abs(frame.cs());
    }
    const int ix = static_cast<int>(std::ceil(rx)) + 1, iy = static_cast<int>(std::ceil(ry)) + 1;
    box_ = {static_cast<int>(std::floor(cx)) - ix, static_cast<int>(std::floor(cy)) - iy, 2 * ix + 1, 2 * iy + 1};
}

} // namespace img

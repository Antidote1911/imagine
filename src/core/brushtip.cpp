#include "brushtip.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>
#include <utility>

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
    const auto axis = [](int n, int j, auto get) {
        const int c = 2 * j;
        const auto at = [&](int i) { return i >= 0 && i < n ? get(i) : 0.0f; };
        return (at(c - 1) + 2 * at(c) + at(c + 1)) / 4;
    };
    w = tip.width, h = tip.height;
    from = tip.data.data();
    while (tent.empty() ? w > 1 || h > 1 : w > 2 || h > 2) {
        // Un dernier pixel est centré juste après un côté pair ; seule la largeur du premier niveau n'en a pas
        Level next{tent.empty() ? (w + 1) / 2 : w / 2 + 1, h == 1 ? 1 : h / 2 + 1, {}};
        const auto nw = static_cast<size_t>(next.w), fw = static_cast<size_t>(w);
        std::vector<float> columns(nw * static_cast<size_t>(h));
        for (size_t y = 0; y < static_cast<size_t>(h); ++y)
            for (size_t x = 0; x < nw; ++x)
                columns[y * nw + x] = axis(w, static_cast<int>(x), [&](int i) { return static_cast<float>(from[y * fw + static_cast<size_t>(i)]); });
        next.data.resize(nw * static_cast<size_t>(next.h));
        for (size_t y = 0; y < static_cast<size_t>(next.h); ++y)
            for (size_t x = 0; x < nw; ++x)
                next.data[y * nw + x] = static_cast<uint16_t>(axis(h, static_cast<int>(y), [&](int i) { return columns[static_cast<size_t>(i) * nw + x]; }) + 0.5f);
        tent.push_back(std::move(next));
        from = tent.back().data.data();
        w = tent.back().w;
        h = tent.back().h;
    }
}

float wholeTipSize(float size) { return std::max(std::floor(size + 0.5f), 1.0f); }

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
    const float side = std::max(w_, h_), ro = std::min(std::max(roundness, 0.5f / radius), 3.0f); // au-delà de 1, une pointe allongée par l'inclinaison
    inverse_ = side / (2 * radius);
    measured = measured && mips_->binary;
    if (measured && !mips_->tent.empty() && 2 * radius < side) {
        reduce(tip, cx, cy, 2 * radius);
        return;
    }
    if (measured && 2 * radius >= side) {
        hotX_ = std::floor(w_ / 2) + 0.5f;
        hotY_ = std::floor(h_ / 2) + 0.5f;
    }
    if (const int level = mips_->levelFor(tip, 2 * radius * std::clamp(ro, 0.25f, 1.0f)); level > 0) {
        const TipMips::Level& l = mips_->reduced[static_cast<size_t>(level - 1)];
        data_ = l.data.data();
        lw_ = l.w;
        lh_ = l.h;
        levelX_ = static_cast<float>(lw_) / w_;
        levelY_ = static_cast<float>(lh_) / h_;
    }
    inverseY_ = inverse_ / ro;
    // La boîte de la pointe tournée ; une pointe projetée garde le carré qui la contient à tout angle
    float rx = radius * std::numbers::sqrt2_v<float> * std::max(ro, 1.0f), ry = rx;
    if (!frame.projected()) {
        const float u = (std::max(hotX_, w_ - hotX_) + 1) / inverse_, v = (std::max(hotY_, h_ - hotY_) + 1) / inverseY_;
        rx = u * std::abs(frame.cs()) + v * std::abs(frame.sn());
        ry = u * std::abs(frame.sn()) + v * std::abs(frame.cs());
    }
    const int ix = static_cast<int>(std::ceil(rx)) + 1, iy = static_cast<int>(std::ceil(ry)) + 1;
    box_ = {static_cast<int>(std::floor(cx)) - ix, static_cast<int>(std::floor(cy)) - iy, 2 * ix + 1, 2 * iy + 1};
}

// Pointe binaire sous sa taille (PhotoCraft, ReducedTip::new) : niveaux et bornes mesurés dans l'application de référence
void SampledTip::reduce(const BrushTip& tip, float cx, float cy, float size)
{
    constexpr float kTouch = 1e-3f; // un pixel qui ne fait que toucher le bord n'est pas peint
    reduced_ = true;
    const auto& levels = mips_->tent;
    const float step = std::max(w_, h_) / wholeTipSize(size);
    const int count = static_cast<int>(levels.size());
    const int level = std::min(static_cast<int>(std::floor(std::log2(step))), count);
    const auto grid = [&](int n) {
        if (n == 0) return Grid{tip.data.data(), tip.width, tip.height, 1};
        const TipMips::Level& l = levels[static_cast<size_t>(n - 1)];
        return Grid{l.data.data(), l.w, l.h, std::ldexp(1.0f, -n)};
    };
    fine_ = grid(level);
    if (level < count) {
        coarse_ = grid(level + 1);
        blend_ = std::clamp(2 - std::ldexp(2.0f, level) / step, 0.0f, 1.0f);
    }
    inverse_ = step;
    hotX_ = static_cast<float>(tip.width / 2);
    hotY_ = static_cast<float>(tip.height / 2);
    // Un niveau adouci atteint un pixel de plus ; une largeur impaire compte comme la paire suivante
    const float more = level >= 1 ? 1.0f : 0.0f;
    const auto span = [&](float hot, int n) {
        const float from = -hot / step - 1;
        return std::pair{from + kTouch, from + 1 + static_cast<float>(n) / step + more - kTouch};
    };
    std::tie(x0_, x1_) = span(hotX_, tip.width + tip.width % 2);
    if (tip.height % 2 == 0) {
        std::tie(y0_, y1_) = span(hotY_, tip.height);
    } else {
        // Une hauteur impaire est centrée, avec les bords mesurés
        const float half = h_ / step * 0.5f + 0.5f;
        const auto [up, down] = level == 0 ? std::pair{-kTouch, -0.12f} : level == 1 ? std::pair{-kTouch, -kTouch} : std::pair{0.02f, 0.02f};
        y0_ = -half - up;
        y1_ = half + down;
    }
    const int left = static_cast<int>(std::floor(cx + x0_)), top = static_cast<int>(std::floor(cy + y0_));
    box_ = {left, top, static_cast<int>(std::ceil(cx + x1_)) - left, static_cast<int>(std::ceil(cy + y1_)) - top};
}

} // namespace img

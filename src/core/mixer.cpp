#include "mixer.h"

#include "brush.h"
#include "brushtexture.h"
#include "paintnative.h"
#include "parallel.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>
#include <numbers>
#include <optional>
#include <vector>

namespace img {

namespace {

constexpr float kSupplyAt1Percent = 390.0f;
constexpr float kSupplyExponent = 0.2357f;
constexpr float kDryStep = 0.45f;
constexpr float kDryFade = 170.0f;

// Un pixel du trait (prémultiplié, 0 à 255) posé dans l'image : mêlé à celui d'avant dans la proportion de la sélection
void store(uint8_t* p, const float* c) // un pixel entièrement sélectionné
{
    for (int k = 0; k < 4; ++k) p[k] = static_cast<uint8_t>(c[k] + 0.5f);
}
void store(uint8_t* p, const uint8_t* before, const float* c, float selected)
{
    for (int k = 0; k < 4; ++k) p[k] = static_cast<uint8_t>(before[k] * (1 - selected) + c[k] * selected + 0.5f);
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

// Les axes propres de la pointe, largeur puis hauteur : la charge se range dans ce repère, que l'inclinaison l'allonge ou non
BrushStroke::Dab upright(BrushStroke::Dab d)
{
    if (!d.turned) return d;
    if (d.lengthened.active()) { // la pointe ronde d'origine, allongée par la Projection
        d.radius *= d.roundness;
        d.roundness = 1;
        d.angle = d.ownAngle;
        d.projection = d.lengthened;
        d.lengthened = {};
        d.turned = false;
        return d;
    }
    d.radius *= d.roundness;
    d.roundness = 1 / d.roundness;
    d.angle -= std::numbers::pi_v<float> / 2;
    d.turned = false;
    return d;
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
Pickup total(const std::vector<Pickup>& rows)
{
    Pickup sum;
    for (const Pickup& p : rows) sum.add(p);
    return sum;
}
template <class F> Pickup pickUp(Rect area, F row)
{
    std::vector<Pickup> rows(static_cast<size_t>(area.h));
    forRows(area, [&](int y) { row(y, rows[static_cast<size_t>(y - area.y)]); });
    return total(rows);
}

// Les valeurs exactes d'une image sous un tampon, ligne par ligne, de n'importe quel fil tant que l'image ne change pas
class NativeRows {
public:
    NativeRows(const TileBuffer& b, const DocumentColor& c, Rect r)
        : n_(static_cast<size_t>(c.format.channels())), tx_(floorDiv(r.x, kTile)), ty_(floorDiv(r.y, kTile)), across_(floorDiv(r.right() - 1, kTile) - tx_ + 1)
    {
        for (int ty = ty_; ty <= floorDiv(r.bottom() - 1, kTile); ++ty)
            for (int tx = tx_; tx < tx_ + across_; ++tx) tiles_.push_back(nativeOf(b, tx, ty, c));
    }
    void read(int x, int y, int n, float* out) const // n pixels depuis (x, y), dans le repère de l'image
    {
        const size_t row = static_cast<size_t>(floorDiv(y, kTile) - ty_) * static_cast<size_t>(across_);
        while (n > 0) {
            const int tx = floorDiv(x, kTile), count = std::min(n, (tx + 1) * kTile - x);
            if (const auto& t = tiles_[row + static_cast<size_t>(tx - tx_)]) readNativeRow(*t, x - tx * kTile, y - floorDiv(y, kTile) * kTile, count, out);
            else std::fill_n(out, static_cast<size_t>(count) * n_, 0.f);
            out += static_cast<size_t>(count) * n_;
            x += count;
            n -= count;
        }
    }
    void release() { tiles_.clear(); } // qui écrit ensuite dans une tuile tenue ici devrait la copier

private:
    size_t n_;
    int tx_, ty_, across_;
    std::vector<std::shared_ptr<const NativePixels>> tiles_;
};

} // namespace

// Les tuiles de travail sous un tampon, dans le repère du plan : n flottants par pixel. En RVB 8 bits, le pixel prémultiplié de
// 0 à 255 ; ailleurs, les valeurs exactes, l'alpha à part
struct MixerStroke::WorkView {
    int tx, ty, across;
    size_t n;
    std::vector<WorkTile*> tiles;
    WorkTile& tile(int cx, int cy) const { return *tiles[static_cast<size_t>(cy - ty) * static_cast<size_t>(across) + static_cast<size_t>(cx - tx)]; }
    float* at(int x, int y) const
    {
        const int cx = floorDiv(x, kTile), cy = floorDiv(y, kTile);
        return tile(cx, cy).px.data() +
               (static_cast<size_t>(y - cy * kTile) * kTile + static_cast<size_t>(x - cx * kTile)) * n;
    }
    // Les pixels [x, right) de la ligne y, tuile par tuile : fn(x, nombre, valeurs)
    template <class F> void row(int x, int right, int y, F fn) const
    {
        for (; x < right;) {
            const int count = std::min(right, (floorDiv(x, kTile) + 1) * kTile) - x;
            fn(x, count, at(x, y));
            x += count;
        }
    }
};

MixerStroke::WorkView MixerStroke::open(Rect r)
{
    const DocumentColor* c = before_.color().get();
    WorkView view{floorDiv(r.x, kTile), floorDiv(r.y, kTile), 0, c ? static_cast<size_t>(c->format.channels()) : 4, {}};
    view.across = floorDiv(r.right() - 1, kTile) - view.tx + 1;
    const int down = floorDiv(r.bottom() - 1, kTile) - view.ty + 1;
    struct Todo {
        size_t at;
        std::shared_ptr<const WorkTile> from; // partagée avec une copie du trait ; nullptr : tuile neuve
    };
    std::vector<Todo> todo;
    view.tiles.resize(static_cast<size_t>(view.across) * static_cast<size_t>(down));
    for (size_t i = 0; i < view.tiles.size(); ++i) {
        const int cx = view.tx + static_cast<int>(i) % view.across, cy = view.ty + static_cast<int>(i) / view.across;
        std::shared_ptr<WorkTile>& t = work_[tileKey(cx, cy)];
        if (!t || t.use_count() > 1) {
            todo.push_back({i, t});
            t = std::make_shared<WorkTile>();
        }
        view.tiles[i] = t.get();
    }
    parallelFor(todo.size(), [&](size_t k) {
        WorkTile& t = *view.tiles[todo[k].at];
        if (todo[k].from) {
            t = *todo[k].from;
            return;
        }
        t.px.assign(static_cast<size_t>(kTile) * kTile * view.n, 0.f);
        const int cx = view.tx + static_cast<int>(todo[k].at) % view.across, cy = view.ty + static_cast<int>(todo[k].at) / view.across;
        if (c) {
            t.before = nativeOf(before_, cx, cy, *c);
            if (t.before)
                for (int y = 0; y < kTile; ++y) readNativeRow(*t.before, 0, y, kTile, &t.px[static_cast<size_t>(y) * kTile * view.n]);
            return;
        }
        std::vector<uint8_t> px(static_cast<size_t>(kTile) * kTile * 4);
        before_.readRect({cx * kTile, cy * kTile, kTile, kTile}, px.data(), kTile * 4);
        for (size_t i = 0; i < px.size(); ++i) t.px[i] = px[i];
    });
    return view;
}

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
    const std::shared_ptr<const TextureImage> texture = tipTexture(b);
    const Footprint shape(b, dabs.front(), texture.get());
    const BrushStroke::Dab d = upright(dabs.front());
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
            if (d.projection.active()) {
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
    const DocumentColor* c = target.pixels.color().get();
    if (!c || c->format.sample == SampleType::U8 || !selection.empty()) before_ = target.pixels;
    else exact_ = true;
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
    walked_ = 0;
    travelled_ = 0;
    hasLast_ = false;
    const ShapeDynamics& sd = brush_.shapeDynamics;
    if (sd.enabled && (sd.angle.control == BrushControl::Direction || sd.angle.control == BrushControl::InitialDirection) && !brush_.buildUp) {
        first_ = First{x, y, pressure, pen};
        spacing_ = dabs_.stepFor(pressure);
        return {};
    }
    return step(x, y, pressure, 0);
}

Rect MixerStroke::finish()
{
    const std::optional<First> first = std::exchange(first_, std::nullopt);
    if (!first) return {};
    dabs_.setPen(first->pen);
    return step(first->x, first->y, first->pressure, 0);
}

Rect MixerStroke::lineTo(float x, float y, float pressure, PenPose pen)
{
    applyPose(brush_, pressure, pen);
    const float dx = x - lastX_, dy = y - lastY_;
    const float len = std::hypot(dx, dy);
    Rect changed{};
    if (len >= 1e-6f) {
        dabs_.setDirection(dx, dy);
        changed = finish();
        float consumed = 0;
        while (carry_ + (len - consumed) >= spacing_) {
            consumed += spacing_ - carry_;
            if (consumed > len) break;
            const float t = consumed / len;
            dabs_.setPen(pen_.toward(pen, t));
            changed = changed.united(step(lastX_ + dx * consumed / len, lastY_ + dy * consumed / len, lastP_ + (pressure - lastP_) * t, consumed));
            carry_ = 0;
        }
        carry_ += len - consumed;
        walked_ += len;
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
        return step(lastX_, lastY_, lastP_, 0);
    }
    Rect changed{};
    for (timeAcc_ += dt; timeAcc_ >= iv; timeAcc_ -= iv) changed = changed.united(step(lastX_, lastY_, lastP_, 0));
    return changed;
}

Rect MixerStroke::step(float x, float y, float pressure, float along)
{
    const auto path = static_cast<float>(walked_ + along);
    spacing_ = dabs_.stepFor(pressure);
    Rect changed{};
    for (const Dab& d : dabs_.nextDabs(x, y, pressure)) changed = changed.united(dab(d, path));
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

Rect MixerStroke::dab(const Dab& d, float path)
{
    const Footprint tip(brush_, d, texture_.get());
    const Rect area = tip.box().intersected(bounds_);

    // Réserve : elle s'épuise le long du chemin parcouru (Charge), et non d'un centre de tampon à l'autre : un pointeur qui
    // revient sur ses pas la vide aussi, et la Diffusion ne compte pas (PhotoCraft #13158)
    const bool first = !hasLast_;
    const float before = travelled_, after = std::isfinite(path) ? std::max(path, before) : before;
    const float wet = std::clamp(m_.wet, 0.0f, 1.0f) * d.wet, mix = std::clamp(m_.mix, 0.0f, 1.0f) * d.mix, flow = std::clamp(m_.flow, 0.0f, 1.0f);
    const float load = std::clamp(m_.load, 0.0f, 1.0f);
    float amount = state_.reservoir ? std::clamp(state_.amount, 0.0f, 1.0f) : 0.0f;
    const float left = mixerSupplyLeft(load, before);
    amount = left > 0 ? amount * mixerSupplyLeft(load, after) / left : 0.0f;
    travelled_ = after;
    hasLast_ = true;
    state_.amount = amount;
    if (area.empty()) return {};
    std::vector<float>& shape = scratch_->shape;
    shape.resize(static_cast<size_t>(area.w) * static_cast<size_t>(area.h));
    const auto cover = [&](int py) {
        float* covered = shape.data() + static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w);
        for (int px = area.x; px < area.right(); ++px) *covered++ = tip.at(px, py);
    };
    if (const std::shared_ptr<const DocumentColor> c = target_.pixels.color()) return dabExact(*c, d, area, amount, first, cover);
    forRows(area, cover);
    const auto cell = [&area](int px, int py) { return static_cast<size_t>(py - area.y) * static_cast<size_t>(area.w) + static_cast<size_t>(px - area.x); };
    const Dab own = upright(d);
    const TipFrame frame(own.angle, own.flipX, own.flipY, own.projection);

    const Rect local = area.translated(-target_.x, -target_.y);
    const WorkView work = open(local);

    // Humidité : la couleur moyenne sous la forme, pondérée par sa couverture et son alpha, est ramassée. Un tampon pose ce que la
    // forme avait ramassé avant lui, ce qu'il ramasse sert au suivant : la peinture est traînée le long du trait sans revenir
    // par-dessus un bord. Le premier tampon du trait, sans tampon avant lui, prend sa part tout de suite (PhotoCraft #33481)
    std::optional<std::array<float, 4>> carried = state_.pickup;
    if (wet > 0) {
        const Pickup got = pickUp(area, [&](int py, Pickup& row) {
            const auto add = [&row](float covered, const auto* c) { // un pixel prémultiplié, 0 à 255
                const float w = mixerPickupWeight(covered), part = w / 255;
                if (w <= 0) return;
                for (size_t k = 0; k < 3; ++k) row.color[k] += static_cast<float>(c[k]) * part;
                row.weight += w;
                row.alpha += static_cast<float>(c[3]) * part;
            };
            const float* covered = &shape[cell(area.x, py)];
            if (sample_) {
                for (int px = area.x; px < area.right(); ++px, ++covered) {
                    if (*covered <= 0) continue;
                    const Rgba8 p = sample_->pixelAt(px, py);
                    const uint8_t raw[4] = {p.r, p.g, p.b, p.a};
                    add(*covered, raw);
                }
                return;
            }
            work.row(local.x, local.right(), py - target_.y, [&](int, int n, const float* c) {
                for (int i = 0; i < n; ++i, c += 4) add(*covered++, c);
            });
        });
        const auto& acc = got.color;
        const float wsum = got.weight, asum = got.alpha;
        if (asum > 1e-6f) {
            const float ca = asum / std::max(wsum, 1e-6f);
            const std::array<float, 4> canvas{acc[0] / asum, acc[1] / asum, acc[2] / asum, 1};
            if (!carried) carried = canvas;
            state_.pickup = carried;
            for (size_t k = 0; k < 4; ++k) (*state_.pickup)[k] += (canvas[k] - (*carried)[k]) * mixerPickupStep(wet, mix) * ca;
            if (first) carried = state_.pickup;
        }
    }
    // Ce qui est déposé : la réserve et la couleur ramassée, dans la proportion du Mélange ; la force du tampon et le poids
    // de la charge dans sa couleur sont distincts (PhotoCraft #11942)
    const bool res = state_.reservoir.has_value(), pick = carried.has_value();
    const float loadStrength = !res ? 0.0f : !pick ? amount : amount * (1 - mix * wet), canvasStrength = pick ? mix * wet : 0.0f;
    const float share = mixerLoadShare(wet, mix), wr = !res ? 0.0f : !pick ? amount : amount * share, wp = pick ? 1 - share : 0.0f;
    const float total = wr + wp, strength = loadStrength + canvasStrength;
    const float stays = pick ? (1 - mixerDragShare(wet, mix)) * wp : 0.0f; // peinture du calque laissée à son pixel
    if (total <= 1e-6f || strength <= 1e-6f) return {};
    std::array<float, 4> paint{};
    for (int k = 0; k < 3; ++k) paint[k] = ((res ? (*state_.reservoir)[k] : 0.0f) * wr + (pick ? (*carried)[k] : 0.0f) * wp) / total;
    paint[3] = 1;
    const float dep = std::min(strength, 1.0f) * flow;
    if (dep <= 0) return {};
    std::vector<uint8_t> buf(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4);
    std::atomic<bool> wrote = false;
    const auto full = [](float v) { return std::clamp(v, 0.0f, 1.0f) * 255; };
    const float solid[3] = {full(paint[0]), full(paint[1]), full(paint[2])};
    const float dragged[3] = {pick ? (*carried)[0] * 255 : 0.0f, pick ? (*carried)[1] * 255 : 0.0f, pick ? (*carried)[2] * 255 : 0.0f};
    forRows(area, [&](int py) {
        const size_t line = cell(area.x, py);
        const Rect row{local.x, py - target_.y, local.w, 1};
        const std::ptrdiff_t stride = static_cast<std::ptrdiff_t>(area.w) * 4;
        target_.pixels.readRect(row, &buf[line * 4], stride);
        thread_local std::vector<uint8_t> chosen, origin; // la sélection, et les pixels d'avant le trait
        if (!selection_.empty()) {
            origin.resize(static_cast<size_t>(stride));
            before_.readRect(row, origin.data(), stride);
            chosen.resize(static_cast<size_t>(area.w));
            selection_.readRow(py, area.x, area.w, chosen.data());
        }
        float laid[3] = {solid[0], solid[1], solid[2]};
        bool any = false;
        work.row(local.x, local.right(), row.y, [&](int x, int count, float* w) {
            for (int i = x - local.x; i < x - local.x + count; ++i, w += 4) {
                const size_t at = line + static_cast<size_t>(i);
                float k = shape[at] * dep, weight = total;
                if (k <= 0 || (lock_ && w[3] <= 0)) continue;
                if (!state_.tip.empty()) {
                    // Charge prise sur l'image : chaque pixel dépose la case de la forme qui tombe sur lui
                    const std::array<float, 4> loaded = loadAt(own, frame, area.x + i, py);
                    const float here = wr * loaded[3], there = loadStrength * loaded[3] + canvasStrength;
                    weight = here + wp;
                    if (weight <= 1e-6f || there <= 1e-6f) continue;
                    for (int c = 0; c < 3; ++c) laid[c] = full((loaded[c] * here + (pick ? (*carried)[c] : 0.0f) * wp) / weight);
                    k *= std::min(there, 1.0f) * flow / dep;
                } else if (stays > 0) {
                    std::copy_n(solid, 3, laid);
                }
                if (stays > 0) {
                    float seen[4] = {w[0], w[1], w[2], w[3]};
                    if (sample_) {
                        const Rgba8 p = sample_->pixelAt(area.x + i, py);
                        seen[0] = p.r, seen[1] = p.g, seen[2] = p.b, seen[3] = p.a;
                    }
                    for (int c = 0; c < 3; ++c) laid[c] += (seen[c] - dragged[c] * seen[3] / 255) * stays / weight;
                }
                k = std::min(k, 1.0f);
                // Source sur destination ; transparence verrouillée : seule la couleur bouge
                const float under = 1 - k, over = lock_ ? k * w[3] / 255 : k;
                for (int c = 0; c < 3; ++c) w[c] = w[c] * under + laid[c] * over;
                if (!lock_) w[3] = w[3] * under + 255 * k;
                // La sélection dose le trait entier, pas chacun de ses tampons
                const int selected = selection_.empty() ? 255 : chosen[static_cast<size_t>(i)];
                if (!selected) continue;
                if (selected == 255) store(&buf[at * 4], w);
                else store(&buf[at * 4], &origin[static_cast<size_t>(i) * 4], w, static_cast<float>(selected) / 255);
                any = true;
            }
        });
        if (any) wrote = true;
    });
    if (!wrote) return {};
    target_.pixels.writeRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    return area;
}

Rect MixerStroke::dabExact(const DocumentColor& c, const Dab& d, Rect area, float amount, bool first, const std::function<void(int)>& cover)
{
    const auto n = static_cast<size_t>(c.format.channels()), a = n - 1;
    const Dab own = upright(d);
    const TipFrame frame(own.angle, own.flipX, own.flipY, own.projection);
    const std::vector<float>& shape = scratch_->shape;
    const auto width = static_cast<size_t>(area.w);
    const float wet = std::clamp(m_.wet, 0.0f, 1.0f) * d.wet, mix = std::clamp(m_.mix, 0.0f, 1.0f) * d.mix, flow = std::clamp(m_.flow, 0.0f, 1.0f);
    const Rect local = area.translated(-target_.x, -target_.y);
    // L'état de la forme garde des couleurs en RVB du document (lumière linéaire en 32 bits)
    const auto native = [&](const std::array<float, 4>& v) { return PaintColor::of(c, {v[0], v[1], v[2], 1.0f}).native; };
    std::optional<std::array<float, 5>> pickup; // ce que la forme portait avant ce tampon : il le pose
    if (state_.pickup) pickup = native(*state_.pickup);

    // D'abord la couverture et ce que la forme ramasse, par bandes de lignes
    const Plane& from = sample_ ? *sample_ : target_;
    std::optional<WorkView> work;
    if (!exact_) work.emplace(open(local));
    std::optional<NativeRows> seen;
    if (wet > 0 && (exact_ || sample_)) seen.emplace(from.pixels, c, area.translated(-from.x, -from.y));
    std::vector<Pickup> rows(static_cast<size_t>(wet > 0 ? area.h : 0));
    const auto gather = [&](size_t band) {
        thread_local std::vector<float> line;
        const int first = area.y + static_cast<int>(band) * kBand;
        for (int py = first; py < std::min(first + kBand, area.bottom()); ++py) {
            cover(py);
            if (wet <= 0) continue;
            line.resize(width * n);
            if (seen) seen->read(area.x - from.x, py - from.y, area.w, line.data());
            else
                work->row(local.x, local.right(), py - target_.y,
                          [&](int x, int count, const float* p) { std::copy_n(p, static_cast<size_t>(count) * n, &line[static_cast<size_t>(x - local.x) * n]); });
            Pickup& row = rows[static_cast<size_t>(py - area.y)];
            const float *covered = &shape[static_cast<size_t>(py - area.y) * width], *p = line.data();
            for (size_t i = 0; i < width; ++i, p += n) {
                const float w = mixerPickupWeight(covered[i]);
                if (w <= 0) continue;
                for (size_t k = 0; k < a; ++k) row.color[k] += p[k] * w * p[a];
                row.weight += w;
                row.alpha += w * p[a];
            }
        }
    };

    // Puis la peinture à déposer
    const bool res = state_.reservoir.has_value();
    float loadStrength = 0, canvasStrength = 0, wr = 0, wp = 0, stays = 0;
    std::array<float, 5> loaded{};
    const auto mixPaint = [&] {
        if (!sample_) seen.reset();
        if (wet > 0) {
            const Pickup got = total(rows);
            std::array<float, 5> acc = got.color;
            const float wsum = got.weight, asum = got.alpha;
            if (asum > 1e-6f) {
                for (size_t k = 0; k < a; ++k) acc[k] /= asum;
                acc[a] = 1;
                if (!pickup) pickup = acc;
                std::array<float, 5> next = *pickup;
                for (size_t k = 0; k < n; ++k) next[k] += (acc[k] - next[k]) * mixerPickupStep(wet, mix) * asum / std::max(wsum, 1e-6f);
                state_.pickup = pixelToRgba(c.format, next.data(), c.cmyk.get());
                if (first) pickup = next;
            }
        }
        loadStrength = !res ? 0.0f : !pickup ? amount : amount * (1 - mix * wet);
        canvasStrength = pickup ? mix * wet : 0.0f;
        const float share = mixerLoadShare(wet, mix);
        wr = !res ? 0.0f : !pickup ? amount : amount * share;
        wp = pickup ? 1 - share : 0.0f;
        stays = pickup ? (1 - mixerDragShare(wet, mix)) * wp : 0.0f;
        if (res) loaded = native(*state_.reservoir);
        return wr + wp > 1e-6f && loadStrength + canvasStrength > 1e-6f && flow > 0;
    };

    // Enfin les pixels, tuile par tuile
    const bool real = c.format.sample == SampleType::F32;
    const int tx0 = floorDiv(local.x, kTile), ty0 = floorDiv(local.y, kTile), across = floorDiv(local.right() - 1, kTile) - tx0 + 1;
    const auto tiles = static_cast<size_t>(across) * static_cast<size_t>(floorDiv(local.bottom() - 1, kTile) - ty0 + 1);
    std::mutex creation;
    std::atomic<bool> wrote = false;
    const auto lay = [&](size_t t) {
        const int tx = tx0 + static_cast<int>(t) % across, ty = ty0 + static_cast<int>(t) / across;
        const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
        std::shared_ptr<const NativePixels> before; // jusqu'à ce que la tuile s'ouvre : seules celles que le tampon change le font
        std::shared_ptr<const NativePixels> origin; // sous une sélection : la tuile d'avant le trait
        thread_local std::vector<float> unpainted;
        thread_local std::vector<uint8_t> chosen; // la sélection, ligne par ligne
        if (work) {
            if (!selection_.empty()) origin = work->tile(tx, ty).before;
            unpainted.assign(static_cast<size_t>(part.w) * n, 0.f);
            chosen.assign(static_cast<size_t>(part.w), 255);
        } else {
            const std::scoped_lock held(creation);
            before = nativeOf(target_.pixels, tx, ty, c);
        }
        std::optional<NativeTileWriter> writer;
        thread_local std::vector<float> line;
        line.resize(static_cast<size_t>(part.w) * n);
        // Ce que dépose un pixel, avant la couverture ; faux s'il n'y a rien
        std::array<float, 5> paint = loaded;
        float strength = 0, weight = 0;
        const auto mixAt = [&](float share) { // la part de la charge à cet endroit de la forme
            const float here = wr * share, laid = loadStrength * share + canvasStrength;
            weight = here + wp;
            if (weight <= 1e-6f || laid <= 1e-6f) return false;
            for (size_t k = 0; k < a; ++k) paint[k] = (paint[k] * here + (pickup ? (*pickup)[k] : 0.0f) * wp) / weight;
            strength = std::min(laid, 1.0f);
            return true;
        };
        const bool plain = state_.tip.empty();
        if (plain && !mixAt(1)) return;
        const std::array<float, 5> solid = paint;
        thread_local std::vector<float> sampled; // l'image échantillonnée, dont chaque pixel garde une part de sa couleur
        for (int ly = part.y; ly < part.bottom(); ++ly) {
            const float* const covered = &shape[static_cast<size_t>(ly - local.y) * width + static_cast<size_t>(part.x - local.x)];
            int left = 0, right = part.w;
            while (left < right && covered[left] <= 0) ++left;
            while (right > left && covered[right - 1] <= 0) --right;
            if (left == right) continue;
            const int x = part.x - tx * kTile, y = ly - ty * kTile, py = ly + target_.y;
            float* const kept = work ? work->at(part.x, ly) : nullptr;
            if (kept) {
                std::copy_n(kept + static_cast<size_t>(left) * n, static_cast<size_t>(right - left) * n, line.data() + static_cast<size_t>(left) * n);
                if (!selection_.empty()) selection_.readRow(py, part.x + left + target_.x, right - left, chosen.data() + left);
                if (origin && std::any_of(chosen.begin() + left, chosen.begin() + right, [](uint8_t v) { return v && v < 255; }))
                    readNativeRow(*origin, x + left, y, right - left, unpainted.data() + static_cast<size_t>(left) * n);
            } else if (const NativePixels* now = writer ? &writer->pixels() : before.get()) readNativeRow(*now, x + left, y, right - left, line.data() + static_cast<size_t>(left) * n);
            else std::fill_n(line.data() + static_cast<size_t>(left) * n, static_cast<size_t>(right - left) * n, 0.f);
            if (stays > 0 && sample_) {
                sampled.resize(static_cast<size_t>(part.w) * n);
                seen->read(part.x + left + target_.x - from.x, py - from.y, right - left, sampled.data() + static_cast<size_t>(left) * n);
            }
            int run = left; // les pixels changés depuis celui-ci ne sont pas encore posés
            const auto put = [&](int end) {
                if (run < end) {
                    if (!writer) {
                        before.reset();
                        writer.emplace(target_.pixels, c, tx, ty, &creation);
                    }
                    writer->setRow(x + run, y, end - run, line.data() + static_cast<size_t>(run) * n);
                }
                run = end + 1;
            };
            for (int i = left; i < right; ++i) {
                float* const p = line.data() + static_cast<size_t>(i) * n;
                const auto laid = [&] {
                    if (covered[i] <= 0 || (lock_ && p[a] <= 0)) return false;
                    const int px = part.x + i + target_.x;
                    if (!plain) {
                        // Charge prise sur l'image : chaque pixel dépose la case de la forme qui tombe sur lui
                        const std::array<float, 4> cell = loadAt(own, frame, px, py);
                        paint = native(cell);
                        if (!mixAt(cell[3])) return false;
                    } else if (stays > 0) {
                        paint = solid;
                    }
                    if (stays > 0) {
                        const float* const under = sample_ ? sampled.data() + static_cast<size_t>(i) * n : p;
                        for (size_t q = 0; q < a; ++q) paint[q] += (under[q] - (*pickup)[q]) * under[a] * stays / weight;
                    }
                    const float k = covered[i] * strength * flow;
                    if (k <= 0) return false;
                    const float under = lock_ ? 1 - k : p[a] * (1 - k), all = lock_ ? 1.0f : k + under;
                    for (size_t q = 0; q < a; ++q) p[q] = (paint[q] * k + p[q] * under) / all;
                    if (!real)
                        for (size_t q = 0; q < a; ++q) p[q] = std::clamp(p[q], 0.0f, 1.0f);
                    if (!lock_) p[a] = all;
                    if (!kept) return true;
                    std::copy_n(p, n, kept + static_cast<size_t>(i) * n);
                    // La sélection dose le trait entier, pas chacun de ses tampons
                    const int selected = chosen[static_cast<size_t>(i)];
                    if (selected && selected < 255) {
                        const float* const o = unpainted.data() + static_cast<size_t>(i) * n;
                        const float s = static_cast<float>(selected) / 255, was = lock_ ? 1 - s : o[a] * (1 - s), now = lock_ ? s : p[a] * s;
                        for (size_t q = 0; q < a; ++q) p[q] = was + now > 0 ? (o[q] * was + p[q] * now) / (was + now) : p[q];
                        if (!lock_) p[a] = was + now;
                    }
                    return selected > 0;
                };
                if (!laid()) put(i);
            }
            put(right);
        }
        if (writer) wrote = true;
    };
    parallelPhases(static_cast<int64_t>(area.w) * area.h >= 40000, static_cast<size_t>((area.h + kBand - 1) / kBand), gather, mixPaint, tiles, lay);
    return wrote ? area : Rect{};
}

} // namespace img

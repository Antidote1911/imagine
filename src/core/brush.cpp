#include "brush.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace img {

BrushStroke::BrushStroke(Plane& layer, const BrushSettings& settings, Rgba8 color, bool erase, Rect clip, Mask selection)
    : layer_(layer), base_(layer.pixels), s_(settings), color_(color), erase_(erase), clip_(clip), selection_(std::move(selection))
{
}

namespace {

uint64_t mix64(uint64_t z)
{
    z += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// Suites du hasard, une par grandeur (rng.rs)
enum Stream : uint64_t { kSize = 1, kAngle, kRoundness, kFlipX, kFlipY, kScatterX, kScatterY, kCount, kOpacity, kFlow, kFgBg, kHue, kSat, kBright };

float randomSigned(uint64_t seed, uint64_t index, uint64_t stream) { return brushRandom(seed, index, stream) * 2 - 1; }

std::array<float, 3> toHsv(float r, float g, float b)
{
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
    float h = 0;
    if (d > 0) {
        if (mx == r) h = std::fmod((g - b) / d + 6.0f, 6.0f);
        else if (mx == g) h = (b - r) / d + 2;
        else h = (r - g) / d + 4;
        h /= 6;
    }
    return {h, mx > 0 ? d / mx : 0.0f, mx};
}

std::array<float, 3> fromHsv(float h, float s, float v)
{
    const float h6 = (h - std::floor(h)) * 6, i = std::floor(h6), f = h6 - i;
    const float p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (static_cast<int>(i)) {
    case 0: return {v, t, p};
    case 1: return {q, v, p};
    case 2: return {p, v, t};
    case 3: return {p, q, v};
    case 4: return {t, p, v};
    default: return {v, p, q};
    }
}

} // namespace

// Bruit d'un pixel (rng.rs, hash2) : uniforme dans [0, 1), fixe pour une position et une graine
float brushNoise(int x, int y, uint64_t salt)
{
    const uint64_t k = (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(y);
    return static_cast<float>(mix64(k ^ (salt * 0xA24BAED4963EE407ull)) >> 40) / static_cast<float>(1ull << 24);
}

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
    return (top + (bottom - top) * ty) / 255.0f;
}

std::shared_ptr<const BrushTip> makeBrushTip(const std::vector<float>& amount, int width, int height)
{
    int x0 = width, y0 = height, x1 = 0, y1 = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (amount[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] > 1e-4f) {
                x0 = std::min(x0, x);
                y0 = std::min(y0, y);
                x1 = std::max(x1, x + 1);
                y1 = std::max(y1, y + 1);
            }
    if (x1 <= x0 || y1 <= y0) return nullptr;
    auto tip = std::make_shared<BrushTip>();
    tip->width = x1 - x0;
    tip->height = y1 - y0;
    tip->data.resize(static_cast<size_t>(tip->width) * static_cast<size_t>(tip->height));
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            tip->data[static_cast<size_t>(y - y0) * static_cast<size_t>(tip->width) + static_cast<size_t>(x - x0)] =
                static_cast<uint8_t>(std::lround(std::clamp(amount[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)], 0.0f, 1.0f) * 255));
    return tip;
}

float brushRandom(uint64_t seed, uint64_t index, uint64_t stream)
{
    const uint64_t h = mix64(seed ^ mix64(index * 0xD1B54A32D192ED03ull ^ stream * 0x8CB92BA72F3D8DD7ull));
    return static_cast<float>(h >> 40) / static_cast<float>(1ull << 24);
}

// Valeur 0..1 d'un pilotage (règle de PhotoCraft, control_value) ; sans stylet, l'inclinaison est nulle
float BrushStroke::controlValue(const BrushDynamic& d, float pressure) const
{
    switch (d.control) {
    case BrushControl::Fade: return 1 - std::min(1.0f, static_cast<float>(step_) / static_cast<float>(std::max(1, d.fadeSteps)));
    case BrushControl::PenPressure: return std::clamp(pressure, 0.0f, 1.0f);
    case BrushControl::Rotation: return 0;
    default: return 1; // Désactivé, inclinaison (stylet droit), molette (1), directions
    }
}

// Angle donné par un pilotage, en degrés (control_angle)
float BrushStroke::controlAngle(const BrushDynamic& d, float pressure, float direction) const
{
    switch (d.control) {
    case BrushControl::Fade: return 360 * std::min(1.0f, static_cast<float>(step_) / static_cast<float>(std::max(1, d.fadeSteps)));
    case BrushControl::PenPressure: return 360 * std::clamp(pressure, 0.0f, 1.0f);
    case BrushControl::StylusWheel: return 360;
    case BrushControl::InitialDirection: return initialDirection_ * 180 / std::numbers::pi_v<float>;
    case BrushControl::Direction: return direction * 180 / std::numbers::pi_v<float>;
    default: return 0;
    }
}

// Multiplicateur 0..1 : le pilotage va du minimum à 1, la gigue réduit au hasard, jamais sous le minimum (scalar)
float BrushStroke::scalar(const BrushDynamic& d, float pressure, float r) const
{
    if (!d.active()) return 1;
    const float mn = std::clamp(d.minimum, 0.0f, 1.0f);
    const float v = (mn + (1 - mn) * controlValue(d, pressure)) * (1 - std::clamp(d.jitter, 0.0f, 1.0f) * r);
    return std::max(v, mn);
}

// Diamètre avant gigue (base_diameter) : la pression de la barre d'options passe avant le pilotage de la taille
float BrushStroke::baseDiameter(float pressure) const
{
    float f = 1;
    const ShapeDynamics& sd = s_.shapeDynamics;
    if (s_.pressureSize) f = std::clamp(pressure, 0.0f, 1.0f);
    else if (sd.enabled && sd.size.control != BrushControl::Off) {
        const float mn = std::clamp(sd.size.minimum, 0.0f, 1.0f);
        f = mn + (1 - mn) * controlValue(sd.size, pressure);
    }
    return s_.size * f;
}

float BrushStroke::radiusFor(float pressure) const { return std::max(baseDiameter(pressure) * 0.5f, 0.5f); }

// Distance jusqu'au tampon suivant : le petit axe de la pointe (sans gigue) fois l'espacement (step_len_for)
float BrushStroke::stepFor(float pressure) const
{
    const float d = std::max(1.0f, baseDiameter(pressure));
    const float axis = !s_.spacingEnabled || s_.square ? d : d * std::clamp(s_.roundness, 0.01f, 1.0f);
    return std::max(0.5f, axis * std::max(0.01f, s_.spacing));
}

std::vector<BrushStroke::Dab> BrushStroke::dabsAt(float x, float y, float pressure, float direction)
{
    std::vector<Dab> out;
    const ShapeDynamics& sd = s_.shapeDynamics;
    const Scattering& sc = s_.scattering;
    const uint64_t seed = s_.seed;
    int count = 1;
    if (sc.enabled) {
        const float n = static_cast<float>(std::clamp(sc.count, 1, 16));
        const float k = scalar(sc.countJitter, pressure, brushRandom(seed, step_, kCount));
        count = std::clamp(static_cast<int>(std::lround(n * k)), 1, 16);
    }
    const float baseD = baseDiameter(pressure);
    // Un fondu de taille à zéro termine le trait
    if (sd.enabled && sd.size.control == BrushControl::Fade && sd.size.minimum <= 0 && baseD <= 0) return out;
    for (int n = 0; n < count; ++n) {
        const uint64_t i = index_++;
        const auto r = [&](uint64_t st) { return brushRandom(seed, i, st); };
        float diameter = baseD, angle = s_.angle, roundness = std::clamp(s_.roundness, 0.01f, 1.0f);
        if (sd.enabled) {
            if (sd.size.jitter > 0) diameter *= std::max(1 - std::clamp(sd.size.jitter, 0.0f, 1.0f) * r(kSize), std::clamp(sd.size.minimum, 0.0f, 1.0f));
            angle += controlAngle(sd.angle, pressure, direction) + randomSigned(seed, i, kAngle) * std::clamp(sd.angle.jitter, 0.0f, 1.0f) * 180;
            // La gigue seule garde un quart de la pointe (mesure de PhotoCraft)
            roundness = std::clamp(roundness * scalar(sd.roundness, pressure, r(kRoundness) * (sd.roundness.control == BrushControl::Off ? 0.75f : 1.0f)), 0.01f, 1.0f);
            if (sd.flipXJitter && r(kFlipX) < 0.5f) angle = -angle;
            if (sd.flipYJitter && r(kFlipY) < 0.5f) angle = -angle;
        }
        if (!s_.tip && s_.flipX != s_.flipY) angle = -angle; // une pointe ronde retournée : son angle en miroir
        Dab d;
        d.radius = std::max(diameter / 2, 0.5f);
        d.x = x;
        d.y = y;
        if (sc.enabled && sc.scatter.jitter > 0) {
            const float amt = sc.scatter.jitter * controlValue(sc.scatter, pressure) * d.radius;
            const float ox = randomSigned(seed, i, kScatterX) * amt, oy = randomSigned(seed, i, kScatterY) * amt;
            if (sc.bothAxes) {
                d.x += ox;
                d.y += oy;
            } else {
                // Perpendiculaire au trait (y vers le bas dans l'image)
                const float dx = std::cos(direction), dy = -std::sin(direction);
                d.x += -dy * ox;
                d.y += dx * ox;
            }
        }
        float opacity = 1, flow = s_.flow * (s_.pressureFlow ? std::clamp(pressure, 0.0f, 1.0f) : 1.0f);
        if (s_.transfer.enabled) {
            BrushDynamic op = s_.transfer.opacity;
            if (s_.pressureOpacity) {
                op.control = BrushControl::Off;
                op.minimum = 0;
            }
            opacity = scalar(op, pressure, r(kOpacity));
            flow *= scalar(s_.transfer.flow, pressure, r(kFlow));
        }
        if (s_.pressureOpacity) opacity *= std::clamp(pressure, 0.0f, 1.0f);
        d.angle = angle * std::numbers::pi_v<float> / 180;
        d.roundness = roundness;
        d.flow = std::clamp(flow, 0.0f, 1.0f);
        d.opacity = std::clamp(opacity, 0.0f, 1.0f);
        d.color = color_;
        const ColorDynamics& cd = s_.colorDynamics;
        if (cd.enabled) {
            const auto dynamicColor = [&](uint64_t index) {
                const auto rr = [&](uint64_t st) { return brushRandom(seed, index, st); };
                const float base = cd.fgBg.control != BrushControl::Off ? 1 - controlValue(cd.fgBg, pressure) : 0.0f;
                const float t = std::clamp(base + (1 - base) * std::clamp(cd.fgBg.jitter, 0.0f, 1.0f) * rr(kFgBg), 0.0f, 1.0f);
                const Rgba8 fg = color_, bg = s_.background;
                const auto mixc = [t](uint8_t a, uint8_t b) { return (a + (b - a) * t) / 255.0f; };
                auto [h, sat, v] = toHsv(mixc(fg.r, bg.r), mixc(fg.g, bg.g), mixc(fg.b, bg.b));
                h += randomSigned(seed, index, kHue) * std::clamp(cd.hueJitter, 0.0f, 1.0f) * 0.5f;
                sat = std::clamp(sat + randomSigned(seed, index, kSat) * std::clamp(cd.saturationJitter, 0.0f, 1.0f), 0.0f, 1.0f);
                const float pu = std::clamp(cd.purity, -1.0f, 1.0f);
                sat = pu >= 0 ? sat + (1 - sat) * pu : sat * (1 + pu);
                v = std::clamp(v + randomSigned(seed, index, kBright) * std::clamp(cd.brightnessJitter, 0.0f, 1.0f), 0.0f, 1.0f);
                const auto o = fromHsv(h, sat, v);
                const auto to8 = [](float c) { return static_cast<uint8_t>(std::lround(std::clamp(c, 0.0f, 1.0f) * 255)); };
                return Rgba8{to8(o[0]), to8(o[1]), to8(o[2]), static_cast<uint8_t>(std::lround(fg.a + (bg.a - fg.a) * t))};
            };
            if (cd.perTip) d.color = dynamicColor(i);
            else {
                if (!strokeColor_) strokeColor_ = dynamicColor(0);
                d.color = *strokeColor_;
            }
        }
        out.push_back(d);
    }
    return out;
}

namespace {
float smoothStep(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// Bords humides à la profondeur du tampon le plus proche (rn : 0 au centre, 1 au bord) ; avec la dureté d'une pointe
// ronde simple, le profil mesuré par PhotoCraft (render.rs, wet_coverage)
float wetCoverage(float coverage, float rn, std::optional<float> hardness)
{
    if (!hardness) return coverage * (0.5f + 0.5f * smoothStep(0.5f, 1.0f, rn));
    const float r = std::clamp(rn, 0.0f, 1.0f);
    const float hard = 0.59f + 0.14f * smoothStep(0.8f, 1.0f, r);
    const float r2 = r * r;
    const float soft = std::min(0.59f + 0.3f * r2 + 2.5f * r2 * r2, 1.5f);
    return std::min(coverage * (soft + (hard - soft) * *hardness), 1.0f);
}
} // namespace

// Dureté du profil mesuré : seulement pour une pointe ronde simple, sans dynamique ni réglage qui la change
std::optional<float> BrushStroke::wetHardness() const
{
    const BrushSettings& b = s_;
    const bool plain = !b.aliased && !b.square && b.roundness >= 1 && b.opacity >= 1 && b.flow >= 1 && b.mode == BlendMode::Normal && !erase_ &&
                       !b.pressureSize && !b.pressureFlow && !b.pressureOpacity && !b.shapeDynamics.enabled && !b.scattering.enabled && !b.colorDynamics.enabled &&
                       !b.transfer.enabled && !b.noise && !b.buildUp && !(b.smoothing.enabled && b.smoothing.amount > 0);
    if (!plain) return std::nullopt;
    return std::clamp(b.hardness, 0.0f, 1.0f);
}

Rect BrushStroke::step(float x, float y, float pressure)
{
    Rect dirty;
    for (const Dab& d : dabsAt(x, y, pressure, direction_)) {
        dirty = dirty.united(dab(d));
        for (const Mirror& m : mirrors_) {
            // Le tampon copié : sa position et l'axe long de sa pointe passent par la copie
            Dab e = d;
            const auto p = m.map(d.x, d.y);
            e.x = static_cast<float>(p[0]);
            e.y = static_cast<float>(p[1]);
            const double vx = std::cos(d.angle), vy = -std::sin(d.angle); // axe long, y vers le bas
            const double wx = m.a * vx + m.b * vy, wy = m.c * vx + m.d * vy;
            e.angle = static_cast<float>(std::atan2(-wy, wx));
            dirty = dirty.united(dab(e));
        }
    }
    ++step_;
    return dirty;
}

Rect BrushStroke::begin(float x, float y, float pressure)
{
    x_ = x;
    y_ = y;
    p_ = pressure;
    next_ = stepFor(pressure);
    Rect dirty = step(x, y, pressure);
    // Aérographe : deux tampons au premier point, un simple clic s'accumule comme dans Photoshop (règle de PhotoCraft)
    if (s_.buildUp) dirty = dirty.united(step(x, y, pressure));
    return dirty;
}

Rect BrushStroke::advanceTime(double ms)
{
    const double dt = ms - time_;
    time_ = std::max(time_, ms);
    if (!s_.buildUp || !(dt > 0) || !std::isfinite(dt)) return {};
    const double iv = 1000.0 / std::max(0.1, static_cast<double>(s_.buildUpRate));
    constexpr int kMaxDabs = 512;
    if (dt > iv * kMaxDabs) {
        // Une longue attente ne rejoue pas tout son retard
        timeAcc_ = 0;
        return step(x_, y_, p_);
    }
    timeAcc_ += dt;
    Rect dirty;
    for (int n = 0; timeAcc_ >= iv && n < kMaxDabs; ++n) {
        timeAcc_ -= iv;
        dirty = dirty.united(step(x_, y_, p_));
    }
    return dirty;
}

Rect BrushStroke::lineTo(float x, float y, float pressure)
{
    const float dx = x - x_, dy = y - y_;
    const float dist = std::hypot(dx, dy);
    Rect dirty;
    if (dist > 0) {
        // Direction du trait (radians, sens inverse des aiguilles d'une montre, y vers le haut)
        direction_ = std::atan2(-dy, dx);
        if (!hasDirection_) {
            initialDirection_ = direction_;
            hasDirection_ = true;
        }
        float pos = next_;
        while (pos <= dist) {
            const float t = pos / dist;
            const float p = p_ + (pressure - p_) * t;
            dirty = dirty.united(step(x_ + dx * t, y_ + dy * t, p));
            pos += stepFor(p);
        }
        next_ = pos - dist;
    }
    x_ = x;
    y_ = y;
    p_ = pressure;
    return dirty;
}

Rect BrushStroke::dab(const Dab& dd)
{
    float cx = dd.x, cy = dd.y;
    float r = dd.radius;
    float flow = dd.flow;
    float inner = r * std::clamp(s_.hardness, 0.0f, 1.0f); // en deçà : pleine couverture
    unsigned opacity = static_cast<unsigned>(std::clamp(s_.opacity, 0.0f, 1.0f) * 255.0f + 0.5f);
    // Plafond du tampon (Transfert) : la couverture monte vers lui, sans le dépasser
    const float ceiling = std::clamp(dd.opacity, 0.0f, 1.0f);
    // Pointe elliptique : les points sont ramenés dans le repère de la pointe (rotation, arrondi)
    const bool elliptic = dd.roundness < 0.999f;
    const BrushTip* sampled = s_.square ? nullptr : s_.tip.get();
    // Pointe échantillonnée : le grand côté de la pointe fait le diamètre du tampon
    const float tipScale = sampled ? static_cast<float>(std::max(sampled->width, sampled->height)) / (2 * std::max(r, 0.5f)) : 1.0f;
    const float ca = std::cos(dd.angle), sa = std::sin(dd.angle), invRound = 1 / std::clamp(dd.roundness, 0.01f, 1.0f);
    // Carré de la gomme Pavé, en pixels entiers du document
    double bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    if (s_.square) {
        const double e = std::max(1.0, static_cast<double>(s_.size));
        const auto span = [e](double v, double& lo, double& hi) {
            lo = std::floor(v - e * 7.0 / 16.0 + 0.5);
            hi = std::max(std::floor(v + e * 9.0 / 16.0 + 0.5), lo + 1);
        };
        span(cx, bx0, bx1);
        span(cy, by0, by1);
        r = static_cast<float>(e);
        flow = 1;
        opacity = 255;
    } else if (s_.aliased) {
        // Centre sur la grille : au milieu d'un pixel pour un diamètre impair, sur un coin pour un pair
        const long n = std::max(1L, std::lround(2 * r));
        const auto snap = [n](float v) { return n % 2 == 1 ? std::floor(v) + 0.5f : std::round(v); };
        cx = snap(cx);
        cy = snap(cy);
        flow = 1;
        inner = r;
    }

    // Zone du tampon dans le document, puis dans le calque (qui a sa propre position)
    const float reach = sampled ? r * 1.4143f : r; // une pointe échantillonnée tournée déborde du cercle
    const Rect box = Rect{static_cast<int>(std::floor(cx - reach - 1)), static_cast<int>(std::floor(cy - reach - 1)),
                          static_cast<int>(std::ceil(2 * reach + 3)), static_cast<int>(std::ceil(2 * reach + 3))}
                         .intersected(clip_);
    if (box.empty() || flow <= 0 || opacity == 0) return {};
    const bool masked = !selection_.empty();
    const Rgba8 f = base_.fillValue();
    const uint8_t outside[4] = {f.r, f.g, f.b, f.a};
    const int ox = layer_.x, oy = layer_.y;
    const Rect local = box.translated(-ox, -oy);

    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty) {
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
            std::unique_ptr<Coverage>* cov = nullptr; // cherchée à la première couverture seulement
            const Tile* base = base_.tile(tx, ty); // absente : valeur de remplissage (transparent, ou gris d'un masque)
            Tile* out = nullptr; // demandée à la première écriture seulement

            for (int y = part.y; y < part.bottom(); ++y) {
                const float fy = static_cast<float>(y + oy) + 0.5f - cy;
                for (int x = part.x; x < part.right(); ++x) {
                    const float fx = static_cast<float>(x + ox) + 0.5f - cx;
                    float d;
                    if (elliptic) {
                        // Axe long selon l'angle (y vers le haut), axe court réduit par l'arrondi
                        const float u = fx * ca - fy * sa, v = fx * sa + fy * ca;
                        d = std::sqrt(u * u + v * v * invRound * invRound);
                    } else {
                        d = std::sqrt(fx * fx + fy * fy);
                    }
                    float a;
                    if (sampled) {
                        // Repère de la pointe : rotation, arrondi (axe vertical écrasé), retournements
                        float u = fx * ca - fy * sa, v = (fx * sa + fy * ca) * invRound;
                        if (s_.flipX) u = -u;
                        if (s_.flipY) v = -v;
                        const float tx = u * tipScale + static_cast<float>(sampled->width) / 2, ty = v * tipScale + static_cast<float>(sampled->height) / 2;
                        if (tx < -1 || ty < -1 || tx > static_cast<float>(sampled->width) + 1 || ty > static_cast<float>(sampled->height) + 1) continue;
                        a = sampled->at(tx, ty);
                        if (s_.aliased) a = a >= 0.5f ? 1.0f : 0.0f;
                        if (a <= 0) continue;
                    } else if (s_.square) {
                        const double px = x + ox, py = y + oy;
                        if (px < bx0 || px >= bx1 || py < by0 || py >= by1) continue;
                        a = 1;
                    } else if (s_.aliased) {
                        if (d > r) continue; // tout ou rien : le centre du pixel dans le disque
                        a = 1;
                    } else {
                        a = std::clamp(r + 0.5f - d, 0.0f, 1.0f); // bord lissé
                        if (a <= 0) continue;
                        if (d > inner && r > inner) {
                            const float t = 1 - (d - inner) / (r - inner);
                            if (t <= 0) continue;
                            a *= t * t * (3 - 2 * t);
                        }
                        if (s_.noise && a < 1) {
                            // Bruit : un grain léger et sans biais, plutôt qu'un tramage presque binaire
                            constexpr uint64_t kNoiseSalt = 0x006E6F697365ull;
                            const float hard = brushNoise(x + ox, y + oy, kNoiseSalt ^ s_.seed) < a ? 1.0f : 0.0f;
                            a += (hard - a) * 0.15f;
                        }
                    }
                    const unsigned sel = masked ? selection_.at(x + ox, y + oy) : 255u;
                    if (sel == 0) continue;

                    if (!cov) cov = &cov_[tileKey(tx, ty)];
                    if (!*cov) *cov = std::make_unique<Coverage>(Coverage{});
                    const int lx = x - tx * kTile, ly = y - ty * kTile;
                    uint16_t& c = (**cov)[static_cast<size_t>(ly) * kTile + lx];
                    const float top = 65535.0f * ceiling;
                    uint16_t* depth = nullptr;
                    bool deeper = false;
                    if (s_.wetEdges) {
                        // Profondeur de ce tampon en ce pixel ; le trait garde la plus grande
                        std::unique_ptr<Coverage>& dt = depth_[tileKey(tx, ty)];
                        if (!dt) dt = std::make_unique<Coverage>(Coverage{});
                        depth = &(*dt)[static_cast<size_t>(ly) * kTile + lx];
                        const auto dd16 = static_cast<uint16_t>(std::clamp(1 - d / std::max(r, 0.5f), 0.0f, 1.0f) * 65535 + 0.5f);
                        if (dd16 > *depth) {
                            *depth = dd16;
                            deeper = true;
                        }
                    }
                    if (c >= top && !deeper) continue;
                    const auto nc = c >= top ? c : static_cast<uint16_t>(c + (top - c) * a * flow + 0.5f);
                    if (nc == c && !deeper) continue;
                    c = nc;

                    if (!out) out = &layer_.pixels.writable(tx, ty);
                    uint8_t* px = out->at(lx, ly);
                    const uint8_t* bp = base ? base->at(lx, ly) : outside;
                    unsigned cov8 = c >> 8;
                    if (depth) cov8 = static_cast<unsigned>(std::lround(wetCoverage(c / 65535.0f, 1 - *depth / 65535.0f, wetHardness()) * 255));
                    const unsigned k = mul255(mul255(cov8, opacity), sel);
                    Rgba8 col = dd.color;
                    if (source_) {
                        // Couleur de la source, en alpha droit
                        const Rgba8 p = source_(x + ox, y + oy);
                        const auto straight = [&p](uint8_t v) { return p.a ? static_cast<uint8_t>(std::min(255, (v * 255 + p.a / 2) / p.a)) : uint8_t(0); };
                        col = {straight(p.r), straight(p.g), straight(p.b), p.a};
                    }
                    if (!erase_ && s_.mode != BlendMode::Normal) {
                        // Autre mode : la couleur, à la couverture du trait, fusionnée sur le calque d'origine
                        const unsigned sa = mul255(col.a, k);
                        const uint8_t src[4] = {static_cast<uint8_t>(mul255(col.r, sa)), static_cast<uint8_t>(mul255(col.g, sa)),
                                                static_cast<uint8_t>(mul255(col.b, sa)), static_cast<uint8_t>(sa)};
                        std::memcpy(px, bp, 4);
                        blendRow(px, src, 1, 255, s_.mode, x + ox, y + oy);
                        if (preserve_ && px[3] != bp[3]) {
                            // Pixels transparents verrouillés : retour à l'alpha d'origine
                            const unsigned was = bp[3], now = px[3];
                            if (was == 0 || now == 0) std::memcpy(px, bp, 4);
                            else {
                                for (int c = 0; c < 3; ++c) px[c] = static_cast<uint8_t>(std::min(was, (px[c] * was + now / 2) / now));
                                px[3] = static_cast<uint8_t>(was);
                            }
                        }
                    } else if (preserve_) {
                        // La couleur à l'alpha du pixel, mélangée selon la couverture ; l'alpha ne change pas
                        const unsigned kk = source_ ? mul255(k, col.a) : k; // une source transparente ne peint rien
                        const unsigned ba = bp[3], inv = 255 - kk;
                        px[0] = static_cast<uint8_t>(mul255(mul255(col.r, ba), kk) + mul255(bp[0], inv));
                        px[1] = static_cast<uint8_t>(mul255(mul255(col.g, ba), kk) + mul255(bp[1], inv));
                        px[2] = static_cast<uint8_t>(mul255(mul255(col.b, ba), kk) + mul255(bp[2], inv));
                        px[3] = static_cast<uint8_t>(ba);
                    } else if (erase_) {
                        const unsigned inv = 255 - k;
                        px[0] = mul255(bp[0], inv);
                        px[1] = mul255(bp[1], inv);
                        px[2] = mul255(bp[2], inv);
                        px[3] = mul255(bp[3], inv);
                    } else if (replace_ && source_) {
                        // Vers la source, en prémultiplié
                        const Rgba8 p = source_(x + ox, y + oy);
                        const unsigned inv = 255 - k;
                        px[0] = static_cast<uint8_t>(mul255(p.r, k) + mul255(bp[0], inv));
                        px[1] = static_cast<uint8_t>(mul255(p.g, k) + mul255(bp[1], inv));
                        px[2] = static_cast<uint8_t>(mul255(p.b, k) + mul255(bp[2], inv));
                        px[3] = static_cast<uint8_t>(mul255(p.a, k) + mul255(bp[3], inv));
                    } else {
                        const unsigned sa = mul255(col.a, k), inv = 255 - sa;
                        px[0] = static_cast<uint8_t>(mul255(col.r, sa) + mul255(bp[0], inv));
                        px[1] = static_cast<uint8_t>(mul255(col.g, sa) + mul255(bp[1], inv));
                        px[2] = static_cast<uint8_t>(mul255(col.b, sa) + mul255(bp[2], inv));
                        px[3] = static_cast<uint8_t>(sa + mul255(bp[3], inv));
                    }
                }
            }
        }
    }
    return box;
}

} // namespace img

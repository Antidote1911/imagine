#include "brush.h"
#include "parallel.h"
#include "pencilrim.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <numbers>
#include <utility>

namespace img {

float brushSizeStep(float size, bool larger)
{
    static const std::vector<float> steps = [] {
        std::vector<float> v{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 15, 20, 25, 30, 35, 40, 45, 50, 60, 70, 80, 90, 100, 125, 150, 175, 200, 250, 300};
        for (int n = 400; n <= 5000; n += 100) v.push_back(static_cast<float>(n));
        return v;
    }();
    size = std::round(size);
    if (larger) {
        const auto it = std::upper_bound(steps.begin(), steps.end(), size);
        return it != steps.end() ? *it : steps.back();
    }
    const auto it = std::lower_bound(steps.begin(), steps.end(), size);
    return it != steps.begin() ? *(it - 1) : steps.front();
}

float brushHardnessStep(float hardness, bool harder)
{
    float quarters = hardness * 4;
    if (std::abs(quarters - std::round(quarters)) < 1e-3f) quarters = std::round(quarters);
    return std::clamp(harder ? std::floor(quarters) + 1 : std::ceil(quarters) - 1, 0.0f, 4.0f) / 4;
}

BrushStroke::BrushStroke(Plane& layer, const BrushSettings& settings, const ToolColor& color, bool erase, Rect clip, Mask selection)
    : layer_(layer), base_(layer.pixels), s_(settings), color_(color), erase_(erase), clip_(clip), selection_(std::move(selection)), exact_(layer.pixels.color())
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
enum Stream : uint64_t { kSize = 1, kAngle, kRoundness, kFlipX, kFlipY, kScatterX, kScatterY, kCount, kOpacity, kFlow, kFgBg, kHue, kSat, kBright, kDepth,
                         kDualX, kDualY, kDualFlip, kWet, kMix };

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

BrushResize::BrushResize(double diameter, double level, bool byAxis)
    : startDiameter_(diameter), startLevel_(std::round(level * 100) / 100), diameter_(diameter), level_(startLevel_), rawDiameter_(diameter),
      rawLevel_(startLevel_), byAxis_(byAxis)
{
}

void BrushResize::move(double x, double y, double zoom)
{
    constexpr double kTravel = 400; // points d'écran de 0 à 100 %
    const auto size = [](double d) { return std::clamp(d, 1.0, 5000.0); }; // sa fraction reste à un autre zoom que 100 % (PhotoCraft #16793)
    const auto percent = [](double v) { return std::round(std::clamp(v, 0.0, 1.0) * 100) / 100; };
    if (!byAxis_) {
        diameter_ = size(startDiameter_ + 2 * x / zoom);
        level_ = percent(startLevel_ + y / kTravel);
        return;
    }
    const double dx = x - x_, dy = y - y_;
    x_ = x;
    y_ = y;
    if (dx == 0 && dy == 0) return;
    if (std::abs(dx) >= 2 * std::abs(dy)) {
        rawDiameter_ += 2 * dx / zoom;
        diameter_ = size(rawDiameter_);
    } else if (std::abs(dy) > 3 * std::abs(dx)) {
        rawLevel_ = std::clamp(rawLevel_ + dy / kTravel, 0.0, 1.0);
        level_ = percent(rawLevel_);
    }
}

float workingGray(const std::array<float, 3>& rgb)
{
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    const float y = 0.2225f * lin(rgb[0]) + 0.7169f * lin(rgb[1]) + 0.0606f * lin(rgb[2]);
    return std::clamp(std::pow(std::max(y, 0.0f), 1 / 1.732f), 0.0f, 1.0f);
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
                static_cast<uint16_t>(std::lround(std::clamp(amount[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)], 0.0f, 1.0f) * 65535));
    return tip;
}

float brushRandom(uint64_t seed, uint64_t index, uint64_t stream)
{
    const uint64_t h = mix64(seed ^ mix64(index * 0xD1B54A32D192ED03ull ^ stream * 0x8CB92BA72F3D8DD7ull));
    return static_cast<float>(h >> 40) / static_cast<float>(1ull << 24);
}

// Valeur 0..1 d'un pilotage (règle de PhotoCraft, control_value) : un stylet droit vaut 1, couché 0
float BrushStroke::rawControl(const BrushDynamic& d, float pressure) const
{
    switch (d.control) {
    case BrushControl::Fade: return 1 - std::min(1.0f, static_cast<float>(step_) / static_cast<float>(std::max(1, d.fadeSteps)));
    case BrushControl::PenPressure: return std::clamp(pressure, 0.0f, 1.0f);
    case BrushControl::PenTilt: return 1 - std::clamp(std::hypot(pen_.tiltX, pen_.tiltY) / 90, 0.0f, 1.0f);
    case BrushControl::StylusWheel: return std::clamp(pen_.wheel, 0.0f, 1.0f);
    case BrushControl::Rotation: return (pen_.rotation - 360 * std::floor(pen_.rotation / 360)) / 360;
    default: return 1; // Désactivé, directions
    }
}

float BrushStroke::controlValue(const BrushDynamic& d, float pressure) const
{
    const float raw = rawControl(d, pressure);
    const bool shaped = d.control != BrushControl::Off && d.control != BrushControl::InitialDirection && d.control != BrushControl::Direction;
    return shaped ? d.curve.eval(raw) : raw;
}

// Angle donné par un pilotage, en degrés (control_angle)
// La pointe est en travers de l'inclinaison
static float tiltAngle(const PenPose& pen)
{
    return pen.tiltX == 0 && pen.tiltY == 0 ? 0.0f : std::atan2(-pen.tiltY, pen.tiltX) * 180 / std::numbers::pi_v<float> + 90;
}

float BrushStroke::controlAngle(const BrushDynamic& d, float pressure, float direction) const
{
    switch (d.control) {
    case BrushControl::Fade: return 360 * std::min(1.0f, static_cast<float>(step_) / static_cast<float>(std::max(1, d.fadeSteps)));
    case BrushControl::PenPressure: return 360 * std::clamp(pressure, 0.0f, 1.0f);
    case BrushControl::PenTilt: return tiltAngle(pen_);
    case BrushControl::StylusWheel: return 360 * std::clamp(pen_.wheel, 0.0f, 1.0f);
    case BrushControl::Rotation: return pen_.rotation;
    case BrushControl::InitialDirection: return initialDirection_ * 180 / std::numbers::pi_v<float>;
    case BrushControl::Direction: return direction * 180 / std::numbers::pi_v<float>;
    default: return 0;
    }
}

namespace {
// Le pilotage va du minimum à 1, la gigue réduit au hasard, jamais sous le minimum
float dynamicScale(const BrushDynamic& d, float control, float r)
{
    const float mn = std::clamp(d.minimum, 0.0f, 1.0f);
    return std::max((mn + (1 - mn) * control) * (1 - std::clamp(d.jitter, 0.0f, 1.0f) * r), mn);
}
} // namespace

// Multiplicateur 0..1 d'un réglage dynamique (scalar)
float BrushStroke::scalar(const BrushDynamic& d, float pressure, float r) const { return d.active() ? dynamicScale(d, controlValue(d, pressure), r) : 1.0f; }

// Humidité et Mélange : sans rotation mesurée ni posée, le pilotage Rotation ne joue pas (PhotoCraft, mixer_scalar)
float BrushStroke::mixerScalar(const BrushDynamic& d, float pressure, float r) const
{
    if (d.control != BrushControl::Rotation) return scalar(d, pressure, r);
    const bool posed = s_.pose.enabled && (s_.pose.overrideRotation || !pen_.pen);
    if (pen_.rotates || pen_.rotation != 0 || posed) return scalar(d, pressure, r);
    BrushDynamic off = d;
    off.control = BrushControl::Off;
    return scalar(off, pressure, r);
}

void applyPose(const BrushSettings& b, float& pressure, PenPose& pen)
{
    const BrushPose& pose = b.pose;
    if (!pose.enabled) return;
    const bool noTilt = !pen.pen && pen.tiltX == 0 && pen.tiltY == 0;
    if (pose.overrideTiltX || noTilt) pen.tiltX = pose.tiltX;
    if (pose.overrideTiltY || noTilt) pen.tiltY = pose.tiltY;
    if (pose.overrideRotation || (!pen.pen && pen.rotation == 0)) pen.rotation = pose.rotation;
    if (pose.overridePressure || !pen.pen) pressure = pose.pressure;
}

void BrushSettings::resizeWithDual(float newSize)
{
    if (dualBrush.enabled && size > 0 && newSize > 0)
        if (const float scaled = dualBrush.size * (newSize / size); scaled > 0) dualBrush.size = std::min(scaled, 5000.0f);
    size = newSize;
}

// Diamètre avant gigue (unfloored_base_diameter) : la pression de la barre d'options passe avant le pilotage de la taille
float BrushStroke::unflooredDiameter(float pressure) const
{
    float f = 1;
    const ShapeDynamics& sd = s_.shapeDynamics;
    if (s_.pressureSize) f = std::clamp(pressure, 0.0f, 1.0f);
    else if (sd.enabled && sd.size.control != BrushControl::Off && sd.size.control != BrushControl::PenTilt) {
        // L'inclinaison ne réduit pas la taille : elle allonge la pointe (tiltHeight)
        const float mn = std::clamp(sd.size.minimum, 0.0f, 1.0f);
        f = mn + (1 - mn) * controlValue(sd.size, pressure);
    }
    return s_.size * f;
}

// La Projection allonge une pointe ronde calculée du côté où penche le stylet (PhotoCraft #28480) ; plate, échantillonnée ou à
// l'arrondi variable, elle n'a pas été mesurée et reste raccourcie
static bool projectionLengthens(const BrushSettings& b)
{
    const ShapeDynamics& sd = b.shapeDynamics;
    return sd.enabled && sd.brushProjection && !b.tip && !b.square && b.roundness >= 1 && sd.roundness.control == BrushControl::Off && sd.roundness.jitter <= 0;
}

// D'un quart de la pente du stylet, courbe qui passe par la pointe mesurée de 41 px : 51 px de long à 45°, 79 à 75° ; au-delà,
// elle ne s'allonge plus. Rien pour un stylet droit ou une inclinaison qui n'est pas un nombre
static TipProjection leanProjection(const PenPose& pen, float diameter)
{
    const auto slope = [](float degrees) { return std::tan(std::clamp(degrees, -89.0f, 89.0f) * std::numbers::pi_v<float> / 180); };
    const float x = slope(pen.tiltX), y = slope(pen.tiltY), lean = std::hypot(x, y);
    if (!(lean > 0)) return {};
    return {std::atan2(-y, x), std::min(1 + 0.25f * std::min(lean, slope(75)), std::max(5000 / diameter, 1.0f))}; // la plus grande taille de forme
}

// Projection d'un tampon de ce diamètre : allongée pour une pointe ronde, raccourcie pour les autres
static TipProjection penProjection(const BrushSettings& b, const PenPose& pen, float diameter)
{
    if (projectionLengthens(b)) return leanProjection(pen, diameter);
    const float tilt = std::clamp(std::hypot(pen.tiltX, pen.tiltY), 0.0f, 90.0f);
    if (!(tilt > 0)) return {};
    return {std::atan2(-pen.tiltY, pen.tiltX), std::max(std::cos(tilt * std::numbers::pi_v<float> / 180), 0.05f)};
}

// L'anneau garde la taille nominale : la pression ne change ni sa taille ni la limite de sa longueur
bool tipFollowsScreen(const BrushSettings& b)
{
    const ShapeDynamics& sd = b.shapeDynamics;
    const bool along = sd.enabled && (sd.angle.control == BrushControl::Direction || sd.angle.control == BrushControl::InitialDirection);
    return !along && !b.square && (b.tip || b.roundness < 1);
}

TipLean penTipLean(const BrushSettings& b, PenPose pen)
{
    const ShapeDynamics& sd = b.shapeDynamics;
    if (!sd.enabled || !pen.pen) return {};
    float pressure = 1;
    applyPose(b, pressure, pen);
    TipLean lean;
    if (sd.angle.control == BrushControl::PenTilt) lean.angle = tiltAngle(pen);
    else if (sd.angle.control == BrushControl::Rotation) lean.angle = pen.rotation;
    if (sd.brushProjection) {
        lean.angle += pen.rotation;
        lean.projection = penProjection(b, pen, b.size);
    }
    return lean;
}

// Taille pilotée par l'inclinaison : la hauteur de la pointe, avant son angle, est multipliée par 1 + échelle × inclinaison / 90°,
// quel que soit le sens où le stylet penche ; la largeur reste (PhotoCraft #27096). La pression de la barre d'options remplace cette
// commande et son échelle ; une pointe plate ou échantillonnée, non mesurée, s'allonge toujours (#28482)
float BrushStroke::tiltHeight() const
{
    const ShapeDynamics& sd = s_.shapeDynamics;
    if (!sd.enabled || sd.size.control != BrushControl::PenTilt || (s_.pressureSize && s_.roundness >= 1 && !s_.tip && !s_.square) || projectionLengthens(s_)) return 1;
    const float k = 1 + std::clamp(sd.tiltScale, 0.0f, 2.0f) * std::clamp(std::hypot(pen_.tiltX, pen_.tiltY), 0.0f, 90.0f) / 90;
    return std::isfinite(k) ? k : 1;
}

// Crayon net dont la pression règle la taille : la trace garde une largeur minimale, 3 pixels au plus et la moitié
// de la taille (PhotoCraft, pencil_pressure_minimum)
float BrushStroke::baseDiameter(float pressure) const
{
    const float d = unflooredDiameter(pressure);
    const bool byPressure = s_.pressureSize || (s_.shapeDynamics.enabled && s_.shapeDynamics.size.control == BrushControl::PenPressure);
    if (!byPressure || !s_.pressureFloor || !s_.aliased || s_.square || s_.hardness < 1 || s_.tip) return d;
    return std::max(d, std::min({std::ceil(s_.size * 0.5f), 3.0f, s_.size}));
}

// Les traits de Gomme mesurés à faible pression : pointe ronde et nette dont la pression règle la taille, à flux et opacité
// entiers, sans lissage, Transfert ni aérographe (PhotoCraft #17701, #19086)
bool BrushStroke::lightEraser(float pressure) const
{
    const ShapeDynamics& sd = s_.shapeDynamics;
    const bool bySize = s_.pressureSize || (sd.enabled && sd.size.control == BrushControl::PenPressure);
    return erase_ && bySize && pressure < 1 && s_.hardness >= 1 && s_.flow >= 1 && s_.opacity >= 1 && !s_.aliased && !s_.square && !s_.tip &&
           !s_.transfer.enabled && !s_.pressureOpacity && !s_.buildUp && !(s_.smoothing.enabled && s_.smoothing.amount > 0);
}

// Un tampon de moins de 3,3 pixels s'étale sur trois rangées environ et n'en vide aucune. Les réglages décident, pas le
// tampon : un trait à gigue ou à pointe aplatie garde partout sa forme ordinaire.
bool BrushStroke::fineEraserDab(float pressure, float baseDiameter, Dab& d) const
{
    // Diamètre, force, cœur, épaule
    static constexpr std::array<std::array<float, 4>, 8> kFine{{{0, 0, 0, 0.95f}, {0.13f, 0.022f, 0, 0.95f}, {0.4f, 0.072f, 0, 1.37f}, {0.67f, 0.183f, 0, 1.52f},
                                                               {0.93f, 0.375f, 0, 1.7f}, {1.33f, 0.67f, 0, 1.72f}, {2.1f, 0.91f, 0.3f, 1.7f}, {3.3f, 1, 1.136f, 1.185f}}};
    const ShapeDynamics& sd = s_.shapeDynamics;
    const bool varied = sd.enabled && (sd.size.jitter > 0 || sd.roundness.jitter > 0 || sd.roundness.control != BrushControl::Off || sd.brushProjection ||
                                       (sd.size.control == BrushControl::PenTilt && sd.tiltScale > 0));
    if (!lightEraser(pressure) || varied || s_.roundness < 1 || s_.scattering.enabled || s_.texture.enabled || s_.dualBrush.enabled || s_.noise || s_.wetEdges ||
        s_.size < kFine.back()[0] || !(baseDiameter >= 0 && baseDiameter < kFine.back()[0]))
        return false;
    size_t i = 1;
    while (baseDiameter >= kFine[i][0]) ++i;
    const auto &from = kFine[i - 1], &to = kFine[i];
    const float t = (baseDiameter - from[0]) / (to[0] - from[0]);
    const auto at = [&](size_t n) { return from[n] + (to[n] - from[n]) * t; };
    d.opacity = at(1);
    d.core = at(2);
    d.shoulder = at(3);
    d.radius = d.core + d.shoulder;
    return true;
}

// Plafond d'un tampon net plus fin qu'un pixel ou deux, réduit par la pression : l'aire réelle de la pointe, pour que
// des tampons répétés n'effacent (Gomme) ou ne restituent (Forme d'historique) pas tout un pixel (PhotoCraft)
float BrushStroke::smallDabCeiling(float pressure, float baseDiameter, float diameter) const
{
    const ShapeDynamics& sd = s_.shapeDynamics;
    if (pressure >= 1 || s_.hardness < 1 || s_.flow < 1 || s_.aliased || s_.square || s_.transfer.enabled || s_.pressureOpacity || s_.tip) return 1;
    const bool sizeByPressure = sd.enabled && sd.size.control == BrushControl::PenPressure;
    if (erase_) {
        constexpr float kSqrt2 = std::numbers::sqrt2_v<float>;
        if (!lightEraser(pressure) || s_.size < kSqrt2 || baseDiameter >= kSqrt2) return 1;
        return std::max(baseDiameter, 0.0f) * std::max(baseDiameter, 0.0f) * 0.5f;
    }
    if (source_ && replace_) {
        const bool byPressure = sd.enabled && sd.size.control != BrushControl::Off ? sizeByPressure : s_.pressureSize;
        if (byPressure && diameter < 2) return std::max(diameter, 0.0f) * std::max(diameter, 0.0f) * 0.25f;
    }
    return 1;
}

float BrushStroke::radiusFor(float pressure) const { return std::max(baseDiameter(pressure) * 0.5f, 0.5f); }

bool onePixelTip(const BrushSettings& b)
{
    return b.size <= 1 && !b.aliased && !b.square && !b.tip && !(b.shapeDynamics.enabled && b.shapeDynamics.brushProjection);
}

// Distance jusqu'au tampon suivant : le petit axe de la pointe (sans gigue) fois l'espacement (step_len_for)
float BrushStroke::stepFor(float pressure) const
{
    if (s_.square && s_.size < 1) return std::max(s_.size * s_.spacing, 1.0f / 32); // un demi-pixel sauterait des pixels couverts
    const float d = std::max(1.0f, baseDiameter(pressure));
    const float axis = !s_.spacingEnabled || s_.square ? d : d * std::min(std::clamp(s_.roundness, 0.01f, 1.0f) * tiltHeight(), 1.0f);
    return std::max(onePixelTip(s_) && tiltHeight() == 1 ? 1.0f : 0.5f, axis * std::max(0.01f, s_.spacing));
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
        Dab d;
        d.flipX = s_.flipX;
        d.flipY = s_.flipY;
        if (sd.enabled) {
            if (sd.size.jitter > 0) diameter *= std::max(1 - std::clamp(sd.size.jitter, 0.0f, 1.0f) * r(kSize), std::clamp(sd.size.minimum, 0.0f, 1.0f));
            angle += controlAngle(sd.angle, pressure, direction) + randomSigned(seed, i, kAngle) * std::clamp(sd.angle.jitter, 0.0f, 1.0f) * 180;
            // La gigue seule garde un quart de la pointe (mesure de PhotoCraft)
            roundness = std::clamp(roundness * scalar(sd.roundness, pressure, r(kRoundness) * (sd.roundness.control == BrushControl::Off ? 0.75f : 1.0f)), 0.01f, 1.0f);
            // La pointe orientée est retournée, pas seulement son image ; avec la Projection, l'angle reste
            if (sd.flipXJitter && r(kFlipX) < 0.5f) {
                d.flipX = !d.flipX;
                if (!sd.brushProjection) angle = -angle;
            }
            if (sd.flipYJitter && r(kFlipY) < 0.5f) {
                d.flipY = !d.flipY;
                if (!sd.brushProjection) angle = -angle;
            }
            if (sd.brushProjection) {
                angle += pen_.rotation;
                (projectionLengthens(s_) ? d.lengthened : d.projection) = penProjection(s_, pen_, diameter);
            }
        }
        if (!s_.tip && s_.flipX != s_.flipY) angle = -angle; // une pointe ronde retournée : son angle en miroir
        if (s_.viewAngle != 0 && tipFollowsScreen(s_)) angle += s_.viewAngle; // après les retournements : ils se font à l'écran
        d.enlarged = baseD > unflooredDiameter(pressure);
        d.pressureSized = pressure < 1 && (s_.pressureSize || (sd.enabled && sd.size.control == BrushControl::PenPressure));
        const bool fine = fineEraserDab(pressure, baseD, d);
        if (!fine) d.radius = std::max(diameter / 2, 0.5f);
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
            d.wet = mixerScalar(s_.transfer.wetness, pressure, r(kWet));
            d.mix = mixerScalar(s_.transfer.mix, pressure, r(kMix));
        }
        if (s_.pressureOpacity) opacity *= std::clamp(pressure, 0.0f, 1.0f);
        opacity *= fine ? d.opacity : smallDabCeiling(pressure, baseD, diameter);
        d.angle = angle * std::numbers::pi_v<float> / 180;
        d.roundness = roundness;
        // La hauteur allongée s'arrête à la plus grande taille de forme
        if (const float height = std::min(tiltHeight(), std::max(5000 / (diameter * roundness), 1.0f)); height > 1 && !s_.square) {
            d.tall = true;
            const long across = std::lround(2 * d.radius);
            const float ro = s_.aliased && !s_.tip && across >= 2 && across <= 3 ? 1.0f : std::min(std::max(roundness, 0.5f / d.radius), 1.0f);
            d.roundness = ro * height;
            if (!s_.tip && d.roundness > 1) { // une ellipse plus haute que large : la même, couchée et tournée d'un quart de tour
                d.turned = true;
                d.radius *= d.roundness;
                d.roundness = 1 / d.roundness;
                d.angle += std::numbers::pi_v<float> / 2;
            }
        }
        if (d.lengthened.active()) { // une ellipse couchée du côté où penche le stylet
            d.tall = d.turned = true;
            d.ownAngle = d.angle;
            d.angle = d.lengthened.angle;
            d.radius *= d.lengthened.scale;
            d.roundness = 1 / d.lengthened.scale;
        }
        if (const BrushTexture& tx = s_.texture; tx.enabled && tx.eachTip) {
            d.depth = std::clamp(tx.depth, 0.0f, 1.0f);
            if (tx.depthJitter.active()) {
                // Le Fondu de la texture va de la profondeur minimale à la profondeur, à l'inverse des autres
                const float control = tx.depthJitter.control == BrushControl::Fade
                                          ? tx.depthJitter.curve.eval(static_cast<float>(step_) / static_cast<float>(std::max(1, tx.depthJitter.fadeSteps)))
                                          : controlValue(tx.depthJitter, pressure);
                d.depth *= dynamicScale(tx.depthJitter, control, r(kDepth));
            }
        }
        d.flow = std::clamp(flow, 0.0f, 1.0f);
        d.opacity = std::clamp(opacity, 0.0f, 1.0f);
        d.color = color_;
        const ColorDynamics& cd = s_.colorDynamics;
        if (cd.enabled) {
            const auto dynamicColor = [&](uint64_t index) {
                const auto rr = [&](uint64_t st) { return brushRandom(seed, index, st); };
                const float base = cd.fgBg.control != BrushControl::Off ? 1 - controlValue(cd.fgBg, pressure) : 0.0f;
                const float t = std::clamp(base + (1 - base) * std::clamp(cd.fgBg.jitter, 0.0f, 1.0f) * rr(kFgBg), 0.0f, 1.0f);
                const ToolColor &fg = color_, &bg = s_.background;
                // Dans les valeurs du document : la lumière linéaire en 32 bits, sinon le sRVB
                const bool linear = exact_ && linearLight(exact_->format);
                const auto from = [linear](const ToolColor& c) {
                    std::array<float, 3> o{c.r / 255.0f, c.g / 255.0f, c.b / 255.0f};
                    if (!linear) return o;
                    if (c.light) return *c.light;
                    for (float& x : o) x = srgbToLinear(x);
                    return o;
                };
                const std::array<float, 3> a = from(fg), b = from(bg);
                const auto mixc = [&](size_t i) { return a[i] + (b[i] - a[i]) * t; };
                auto [h, sat, v] = toHsv(mixc(0), mixc(1), mixc(2));
                h += randomSigned(seed, index, kHue) * std::clamp(cd.hueJitter, 0.0f, 1.0f) * 0.5f;
                sat = std::clamp(sat + randomSigned(seed, index, kSat) * std::clamp(cd.saturationJitter, 0.0f, 1.0f), 0.0f, 1.0f);
                const float pu = std::clamp(cd.purity, -1.0f, 1.0f);
                sat = pu >= 0 ? sat + (1 - sat) * pu : sat * (1 + pu);
                v = std::clamp(v + randomSigned(seed, index, kBright) * std::clamp(cd.brightnessJitter, 0.0f, 1.0f), 0.0f, 1.0f);
                const auto o = fromHsv(h, sat, v);
                const auto to8 = [linear](float c) { return static_cast<uint8_t>(std::lround(std::clamp(linear ? linearToSrgb(c) : c, 0.0f, 1.0f) * 255)); };
                ToolColor made(to8(o[0]), to8(o[1]), to8(o[2]), static_cast<uint8_t>(std::lround(fg.a + (bg.a - fg.a) * t)));
                // Un document qui n'est pas en RVB 8 bits garde la couleur tirée, sans l'arrondir (PhotoCraft)
                if (exact_) made.light = linear ? std::array{o[0], o[1], o[2]} : std::array{srgbToLinear(o[0]), srgbToLinear(o[1]), srgbToLinear(o[2])};
                return targetColor_ ? targetColor_(made) : made;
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
// Cœur et largeur de l'épaule, en fraction du rayon, pour une dureté de 0, 10… 100 % (mesures de PhotoCraft)
constexpr float kTipShape[11][2] = {{0.00f, 0.664f}, {0.14f, 0.58f}, {0.28f, 0.50f}, {0.40f, 0.44f}, {0.52f, 0.36f}, {0.63f, 0.29f},
                                    {0.70f, 0.24f},  {0.78f, 0.19f}, {0.84f, 0.15f}, {0.89f, 0.11f}, {1.00f, 0.0f}};

// exp(−u) en six carrés : zéro exact à partir de u = 64
float softExp(float u)
{
    float g = std::clamp(1 - u / 64, 0.0f, 1.0f);
    for (int i = 0; i < 6; ++i) g *= g;
    return g;
}

float smoothStep(float e0, float e1, float x)
{
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

} // namespace

float wetCoverage(float coverage, float rn, bool measured)
{
    if (!measured) return coverage * (0.5f + 0.5f * smoothStep(0.5f, 1.0f, rn));
    if (coverage <= 0.5f) return 1.5f * coverage;
    const float t = 2 * std::min(coverage, 1.0f) - 1;
    return 0.75f - 0.16f * t * t;
}

float blockEdge(double zoom, double displayScale)
{
    if (!std::isfinite(zoom) || zoom <= 0) zoom = 1;
    const auto at = [&](double step) { return displayScale == 1 && std::abs(zoom - step) < 5e-5; };
    if (at(1.0 / 3)) return kBlockEdgeAtOneThird;
    if (at(2.0 / 3)) return 23.5f; // un demi-pixel sous 24 : l'arrondi de chaque bord donne 23 ou 24
    const auto edge = static_cast<float>(std::clamp(16 / zoom, 1.0 / 16, 5000.0));
    if (std::abs(edge - 1) < 1e-5f) return 1; // l'arrondi d'un zoom de 1600 % ne fait pas manquer un clic
    return edge == kBlockEdgeAtOneThird ? std::nextafter(edge, 5000.0f) : edge;
}

TipProfile::TipProfile(float radius, float hardness)
{
    const float h = std::clamp(hardness, 0.0f, 1.0f) * 10;
    const int i = std::min(static_cast<int>(h), 9);
    const float t = h - static_cast<float>(i);
    const float r0 = kTipShape[i][0] + (kTipShape[i + 1][0] - kTipShape[i][0]) * t;
    const float s = kTipShape[i][1] + (kTipShape[i + 1][1] - kTipShape[i][1]) * t;
    radius = std::max(radius, 0.0f);
    const float edge = std::max(std::min(1.2f, 0.3f * radius), 0.25f); // bord lissé : 1,2 pixel, moins pour une petite pointe
    core = std::max(std::min(r0 * radius, radius - edge), 0.0f);
    shoulder = std::max(s * radius, edge);
    reach = core + 2.6f * shoulder;
}

TipProfile TipProfile::eraserBuildUp(float radius, float hardness)
{
    TipProfile p(radius, hardness);
    if (hardness > 0) return p;
    p.core = 0;
    p.shoulder = std::max(0.75f * radius, p.shoulder);
    p.power = 2.3f;
    p.reach = p.shoulder * std::pow(6.76f, 1 / p.power);
    return p;
}

float TipProfile::falloff(float d) const
{
    if (d <= core) return 1;
    const float x = (d - core) / shoulder;
    return softExp(power == 2 ? x * x : std::pow(x, power));
}

RoundTip::RoundTip(float cx, float cy, float radius, float hardness, float angle, float roundness, bool eraserBuildUp, const TipProjection& projection)
    : cx_(cx), cy_(cy), ro_(std::min(std::max(roundness, 0.5f / radius), 1.0f)), rm_(std::max(radius * ro_, 0.5f)), frame_(angle, false, false, projection),
      plain_(ro_ >= 1 && !frame_.projected()), profile_(eraserBuildUp ? TipProfile::eraserBuildUp(rm_, hardness) : TipProfile(rm_, hardness)), small_(rm_ < 3),
      hardEllipse_(hardness >= 1 && ro_ < 1 && !small_ && !eraserBuildUp && !frame_.projected())
{
}

// Distance au centre, rapportée au petit axe
inline float RoundTip::distance(float dx, float dy) const { return plain_ ? std::sqrt(dx * dx + dy * dy) : framedDistance(dx, dy); }

[[gnu::noinline]] float RoundTip::framedDistance(float dx, float dy) const
{
    float u, v;
    frame_.map(dx, dy, u, v);
    u *= ro_;
    return std::sqrt(u * u + v * v);
}

float RoundTip::depth(int x, int y) const
{
    return distance(static_cast<float>(x) + 0.5f - cx_, static_cast<float>(y) + 0.5f - cy_) / rm_;
}

float RoundTip::at(int x, int y) const { return value(x, y); }

[[gnu::always_inline]] inline float RoundTip::value(int x, int y) const
{
    const float dx = static_cast<float>(x) + 0.5f - cx_, dy = static_cast<float>(y) + 0.5f - cy_;
    if (square_) return std::max(1 - std::abs(dx), 0.0f) * std::max(1 - std::abs(dy), 0.0f);
    const float d = distance(dx, dy), reach = std::max(profile_.reach, rm_);
    if (hardEllipse_) {
        // Distance signée au bord au premier ordre, en pixels du document : la distance radiale comprimée étirerait
        // l'épaule d'un pixel le long du grand axe (PhotoCraft #18101)
        if (!std::isfinite(d) || d >= reach + 0.5f || d > rm_ + 1) return 0;
        if (d < rm_ - 1) return 1;
        float u, v;
        frame_.map(dx, dy, u, v);
        const float gradient = std::hypot(u * ro_ * ro_, v);
        return gradient > 0 ? std::clamp(0.5f + (rm_ - d) * d / gradient, 0.0f, 1.0f) : 1.0f;
    }
    if (!small_) return d >= reach + 0.5f ? 0.0f : profile_.falloff(d);
    if (d >= reach + 0.75f) return 0;
    float sum = 0;
    for (const float oy : {-0.375f, -0.125f, 0.125f, 0.375f})
        for (const float ox : {-0.375f, -0.125f, 0.125f, 0.375f}) sum += profile_.falloff(distance(dx + ox, dy + oy));
    return sum / 16;
}

Rect RoundTip::box() const
{
    const float e = (std::max(profile_.reach, rm_) + 0.75f) / ro_;
    const int x0 = static_cast<int>(std::floor(cx_ - e)), y0 = static_cast<int>(std::floor(cy_ - e));
    return {x0, y0, static_cast<int>(std::ceil(cx_ + e)) - x0, static_cast<int>(std::ceil(cy_ + e)) - y0};
}

void thresholdBrush(BrushSettings& b)
{
    if (b.mode == BlendMode::Dissolve) return;
    b.flow = b.opacity < 0.5f ? 0.0f : 1.0f;
    if (b.opacity < 0.5f) b.opacity = 0;
    b.hardness = 1;
    const ShapeDynamics& sd = b.shapeDynamics;
    // Un arrondi minimal de 100 % tient la commande et la gigue d'arrondi au cercle entier
    const bool squashed = sd.enabled && ((sd.roundness.active() && sd.roundness.minimum < 1) || sd.brushProjection ||
                                         (sd.size.control == BrushControl::PenTilt && sd.tiltScale > 0));
    if (b.tip || b.square || b.roundness < 1 || squashed || b.dualBrush.enabled || b.texture.enabled || b.wetEdges) {
        b.selectionSwitch = std::exchange(b.opacity, 1.0f); // la pointe garde sa forme de pleine opacité
        return;
    }
    b.aliased = b.opacitySwitch = true;
    b.pressureFloor = false; // mesurée pour le Crayon seulement
}

bool measuredSampledTip(const BrushSettings& b, SampleType sample)
{
    const ShapeDynamics& sd = b.shapeDynamics;
    const bool moving = sd.enabled && (sd.size.active() || sd.angle.active() || sd.roundness.active() || sd.flipXJitter || sd.flipYJitter || sd.brushProjection);
    return b.tip && sample != SampleType::F32 && !b.aliased && !b.pressureSize && !moving;
}

bool measuredWetEdges(const BrushSettings& b, bool erase)
{
    return !b.tip && !b.texture.enabled && !b.dualBrush.enabled && !b.pose.enabled && !b.aliased && !b.square && b.mode == BlendMode::Normal && !erase &&
                       !b.pressureSize && !b.pressureFlow && !b.pressureOpacity && !b.shapeDynamics.enabled && !b.scattering.enabled && !b.colorDynamics.enabled &&
                       !b.transfer.enabled && !b.noise && !b.buildUp && !(b.smoothing.enabled && b.smoothing.amount > 0);
}

void BrushStroke::setDirection(float dx, float dy)
{
    direction_ = std::atan2(-dy, dx); // radians, sens inverse des aiguilles d’une montre, y vers le haut
    if (!hasDirection_) {
        initialDirection_ = direction_;
        hasDirection_ = true;
    }
}

std::vector<BrushStroke::Dab> BrushStroke::nextDabs(float x, float y, float pressure)
{
    auto dabs = dabsAt(x, y, pressure, direction_);
    ++step_;
    return dabs;
}

std::array<float, 2> BrushStroke::placed(size_t pass, float x, float y) const
{
    if (pass == 0) return {x, y};
    const std::optional<Mirror> m = pass <= mirrors_.size() ? mirrors_[pass - 1] : localMirror_(x, y);
    if (!m) return {x, y};
    const auto q = m->map(x, y);
    return {static_cast<float>(q[0]), static_cast<float>(q[1])};
}

template<class Step>
Rect BrushStroke::eachPass(Step step)
{
    Rect dirty = step(size_t(0));
    const size_t n = copies_.size() - (mirrorApart_ && localMirror_ ? 1 : 0);
    for (pass_ = 1; pass_ <= n; ++pass_) {
        BrushPass& copy = copies_[pass_ - 1];
        std::swap(static_cast<BrushPass&>(*this), copy);
        dirty = dirty.united(step(pass_));
        std::swap(static_cast<BrushPass&>(*this), copy);
    }
    pass_ = 0;
    return dirty;
}

Rect BrushStroke::step(float x, float y, float pressure)
{
    Rect dirty;
    for (const Dab& d : nextDabs(x, y, pressure)) dirty = dirty.united(dab(d));
    steppedX_ = x;
    steppedY_ = y;
    return dirty;
}

// Forme double : les tampons de la seconde pointe à un pas de son propre trait (PhotoCraft, DualBuilder)
void BrushStroke::dualStep(float x, float y)
{
    const DualBrush& b = s_.dualBrush;
    const uint64_t seed = s_.seed ^ 0xD0A1;
    Dab d;
    d.radius = std::max(b.size / 2, 0.5f);
    d.angle = b.angle * std::numbers::pi_v<float> / 180;
    d.roundness = std::clamp(b.roundness, 0.01f, 1.0f);
    const float amount = std::clamp(b.scatter, 0.0f, 10.0f) * d.radius;
    for (int n = std::clamp(b.count, 1, 16); n > 0; --n) {
        const uint64_t i = dualIndex_++;
        const float ox = randomSigned(seed, i, kDualX) * amount, oy = randomSigned(seed, i, kDualY) * amount;
        d.x = x + (b.bothAxes ? ox : std::sin(direction_) * ox);
        d.y = y + (b.bothAxes ? oy : std::cos(direction_) * ox);
        d.flipX = b.flip && brushRandom(seed, i, kDualFlip) < 0.5f;
        dualDab(d);
    }
}

namespace {
// Centre du pixel (offset 0,5) ou coin (0) qui tient v (PhotoCraft, grid_cell)
float gridCell(double v, double offset)
{
    double w = v - offset + 0.5;
    if (std::abs(w - std::round(w)) < 1e-5) w = std::round(w);
    return static_cast<float>(std::floor(w) + offset);
}
double gridOffset(float diameter) { return std::max(1L, std::lround(diameter)) % 2 == 1 ? 0.5 : 0.0; }
} // namespace

float pencilCenter(double v, float diameter) { return gridCell(v, gridOffset(diameter)); }
// Juste sous un demi : un pointeur sur le bord d'un pixel, ou un millième avant, compte dans ce pixel
double pencilPointer(double v, float diameter) { return gridOffset(diameter) == 0 ? v - (0.5 - 1e-3) : v; }

// Une petite pointe nette dont les tampons se suivent à un pixel au plus avance pixel par pixel
bool BrushStroke::pixelGrid() const { return s_.aliased && !s_.square && s_.size * std::max(s_.spacing, 0.01f) <= 1; }

// Un pas par pixel le long du grand axe du segment : un escalier propre, sans angle doublé (PhotoCraft, grid_steps)
Rect BrushStroke::gridTo(float x, float y, float pressure)
{
    const double offset = gridOffset(s_.size);
    const double dx = x - x_, dy = y - y_;
    const bool steep = std::abs(dy) > std::abs(dx) * (1 + 1e-6);
    const double am = steep ? y_ : x_, an = steep ? x_ : y_, dm = steep ? dy : dx, dn = steep ? dx : dy;
    const double m0 = gridCell(am, offset), m1 = gridCell(am + dm, offset), dir = m1 > m0 ? 1 : -1;
    Rect dirty;
    for (int i = 1, n = static_cast<int>(std::abs(m1 - m0)); i <= n; ++i) {
        const double c = m0 + dir * i, t = (c - am) / dm;
        pen_ = penLast_.toward(penTo_, static_cast<float>(std::clamp(t, 0.0, 1.0)));
        const float cn = gridCell(an + dn * t, offset), cm = static_cast<float>(c);
        const float qx = steep ? cn : cm, qy = steep ? cm : cn, qp = p_ + (pressure - p_) * static_cast<float>(std::clamp(t, 0.0, 1.0));
        // Un virage peut laisser un petit trou entre deux segments : les pixels manquants sont posés
        if (cell_ && std::max(std::abs(qx - (*cell_)[0]), std::abs(qy - (*cell_)[1])) <= 16) {
            float bx = (*cell_)[0], by = (*cell_)[1];
            while (std::abs(qx - bx) > 1.5f || std::abs(qy - by) > 1.5f) {
                if (std::abs(qx - bx) > 0.5f) bx += qx > bx ? 1.0f : -1.0f;
                if (std::abs(qy - by) > 0.5f) by += qy > by ? 1.0f : -1.0f;
                dirty = dirty.united(step(bx, by, qp));
            }
        }
        dirty = dirty.united(step(qx, qy, qp));
        cell_ = {qx, qy, qp};
    }
    return dirty;
}

std::vector<double> previewTimes(const std::vector<std::array<float, 2>>& points, double size)
{
    constexpr double kFirstGap = 0.1, kLastGap = 2.5; // écart des premiers et des derniers tampons, en largeurs de pointe
    const auto step = [&](size_t i) { return static_cast<double>(std::hypot(points[i][0] - points[i - 1][0], points[i][1] - points[i - 1][1])); };
    double length = 0;
    for (size_t i = 1; i < points.size(); ++i) length += step(i);
    std::vector<double> out(points.size(), 0);
    if (!(length > 0) || !(size > 0)) return out;
    double at = 0;
    for (size_t i = 1; i < points.size(); ++i) {
        const double d = step(i), gap = kFirstGap + (kLastGap - kFirstGap) * (at + d / 2) / length;
        out[i] = out[i - 1] + d * SpeedSpacing::kMs / (gap * size);
        at += d;
    }
    return out;
}

Rect BrushStroke::finish()
{
    if (aimFirst_) {
        const bool apart = std::exchange(mirrorApart_, false); // la copie d'un tracé finit aussi
        const Rect dirty = eachPass([this](size_t) { return first_ ? flushed(stepFirst()) : Rect{}; });
        mirrorApart_ = apart;
        return dirty;
    }
    if (!s_.square) return {};
    return eachPass([this](size_t) { return steppedX_ == x_ && steppedY_ == y_ ? Rect{} : flushed(step(x_, y_, p_)); });
}

void BrushStroke::aimFirst()
{
    const ShapeDynamics& sd = s_.shapeDynamics;
    aimFirst_ = sd.enabled && (sd.angle.control == BrushControl::Direction || sd.angle.control == BrushControl::InitialDirection) && !s_.buildUp && !s_.square;
}

Rect BrushStroke::stepFirst()
{
    const std::optional<First> first = std::exchange(first_, std::nullopt);
    if (!first) return {};
    pen_ = first->pen;
    return step(first->x, first->y, first->pressure);
}

// Ce que les réglages décident pour tout le trait
void BrushStroke::prepare()
{
    dual_ = s_.dualBrush.enabled && !dabColor_; // Impressionniste : les pointes principales seules
    const DualBrush& d = s_.dualBrush;
    dualMeasured_ = !d.tip && d.roundness >= 1 && !d.flip && !(d.bothAxes && d.count > 1);
    if (s_.texture.enabled) {
        const BrushTexture& t = s_.texture;
        texture_ = std::make_shared<const TextureImage>(t.pattern, t.scale, t.brightness, t.contrast, t.invert);
        if (texture_->empty()) texture_.reset();
    }
    strokeTexture_ = texture_ && !s_.texture.eachTip;
    opacity_ = s_.square ? 1.0f : std::clamp(s_.opacity, 0.0f, 1.0f);
    plainTip_ = s_.tip || s_.aliased || s_.hardness >= 1;
    mixing_ = s_.colorDynamics.enabled && s_.colorDynamics.perTip && !erase_ && !source_ && !dabColor_;
    wetMeasured_ = measuredWetEdges(s_, erase_);
    const bool shifted = std::ranges::all_of(mirrors_, [](const Mirror& m) { return m.a == 1 && m.b == 0 && m.c == 0 && m.d == 1; });
    measuredTip_ = shifted && !localMirror_ && !dual_ && measuredSampledTip(s_, exact_ ? exact_->format.sample : SampleType::U8);
}

// La couleur d'un tampon : celle du trait, ou celle qu'a tirée la Dynamique de la couleur, à sa précision
static PaintColor dabPaint(const DocumentColor& c, const ToolColor& t)
{
    if (!t.light || linearLight(c.format)) return PaintColor::fromTool(c, t);
    const std::array<float, 3> v = codedRgb(t);
    return PaintColor::fromSrgb(c, {v[0], v[1], v[2], static_cast<float>(t.a) / 255.f});
}

Rect BrushStroke::begin(float x, float y, float pressure, PenPose pen)
{
    onPointerGrid(x, y);
    applyPose(s_, pressure, pen);
    prepare();
    copies_.assign(mirrors_.size() + (localMirror_ ? 1 : 0), {});
    const bool apart = std::exchange(mirrorApart_, false); // le premier point n'est pas lissé
    const Rect dirty = eachPass([&](size_t pass) {
        const auto [px, py] = placed(pass, x, y);
        return start(px, py, pressure, pen);
    });
    mirrorApart_ = apart;
    return dirty;
}

void BrushStroke::onPointerGrid(float& x, float& y) const
{
    if (!s_.pointerGrid || !s_.aliased || s_.square) return;
    x = static_cast<float>(pencilPointer(x, s_.size));
    y = static_cast<float>(pencilPointer(y, s_.size));
}

Rect BrushStroke::lineTo(float x, float y, float pressure, PenPose pen)
{
    onPointerGrid(x, y);
    applyPose(s_, pressure, pen);
    return eachPass([&](size_t pass) {
        const auto [px, py] = placed(pass, x, y);
        return advance(px, py, pressure, pen);
    });
}

Rect BrushStroke::mirrorTo(float x, float y, float pressure, PenPose pen)
{
    if (!localMirror_ || copies_.empty()) return {};
    if (s_.pointerGrid) // le décalage est celui du pointeur, avant la symétrie
        if (const std::optional<Mirror> back = localMirror_(x, y)) {
            const auto from = back->map(x, y);
            auto fx = static_cast<float>(from[0]), fy = static_cast<float>(from[1]);
            onPointerGrid(fx, fy);
            const auto to = back->map(fx, fy);
            x = static_cast<float>(to[0]);
            y = static_cast<float>(to[1]);
        }
    applyPose(s_, pressure, pen);
    pass_ = copies_.size();
    std::swap(static_cast<BrushPass&>(*this), copies_.back());
    const Rect dirty = advance(x, y, pressure, pen);
    std::swap(static_cast<BrushPass&>(*this), copies_.back());
    pass_ = 0;
    return dirty;
}

Rect BrushStroke::advanceTime(double ms)
{
    const bool apart = std::exchange(mirrorApart_, false); // le temps passe pour toutes les copies
    const Rect dirty = eachPass([&](size_t) { return wait(ms); });
    mirrorApart_ = apart;
    return dirty;
}

Rect BrushStroke::start(float x, float y, float pressure, const PenPose& pen)
{
    x_ = x;
    y_ = y;
    p_ = pressure;
    pen_ = penLast_ = pen;
    next_ = stepFor(pressure);
    if (pixelGrid()) cell_ = {gridCell(x, gridOffset(s_.size)), gridCell(y, gridOffset(s_.size)), pressure};
    Rect dirty;
    if (aimFirst_) first_ = First{x, y, pressure, pen};
    else dirty = step(x, y, pressure);
    // Aérographe : deux tampons au premier point, un simple clic s'accumule comme dans Photoshop (règle de PhotoCraft)
    if (s_.buildUp) dirty = dirty.united(step(x, y, pressure));
    if (dual_) {
        dualNext_ = dualSpacing();
        dualStep(x, y);
    }
    return flushed(dirty);
}

Rect BrushStroke::wait(double ms)
{
    const double dt = ms - time_;
    time_ = std::max(time_, ms);
    if (!s_.buildUp || !(dt > 0) || !std::isfinite(dt)) return {};
    const double iv = 1000.0 / std::max(0.1, static_cast<double>(s_.buildUpRate));
    constexpr int kMaxDabs = 512;
    if (dt > iv * kMaxDabs) {
        // Une longue attente ne rejoue pas tout son retard
        timeAcc_ = 0;
        return flushed(step(x_, y_, p_));
    }
    timeAcc_ += dt;
    Rect dirty;
    for (int n = 0; timeAcc_ >= iv && n < kMaxDabs; ++n) {
        timeAcc_ -= iv;
        dirty = dirty.united(step(x_, y_, p_));
    }
    return flushed(dirty);
}

Rect BrushStroke::advance(float x, float y, float pressure, const PenPose& pen)
{
    penTo_ = pen;
    const float dx = x - x_, dy = y - y_;
    const float dist = std::hypot(dx, dy);
    Rect dirty;
    if (dist > 0) {
        setDirection(dx, dy);
        dirty = stepFirst();
        float pos = next_;
        const bool timed = !s_.spacingEnabled && !s_.square && speed_.segment(pen.ms, dist, [&](float t) {
            pen_ = penLast_.toward(pen, t);
            dirty = dirty.united(step(x_ + dx * t, y_ + dy * t, p_ + (pressure - p_) * t));
        });
        if (timed) {
            cell_.reset(); // le trait avance sans pas de pixel : le segment suivant repart de zéro
            pos = dist + next_;
        } else if (pixelGrid()) {
            dirty = dirty.united(gridTo(x, y, pressure));
            pos = dist + next_;
        }
        while (pos <= dist) {
            const float t = pos / dist;
            const float p = p_ + (pressure - p_) * t;
            pen_ = penLast_.toward(pen, t);
            dirty = dirty.united(step(x_ + dx * t, y_ + dy * t, p));
            pos += stepFor(p);
        }
        next_ = pos - dist;
        if (dual_) {
            for (pos = dualNext_; pos <= dist; pos += dualSpacing()) dualStep(x_ + dx * pos / dist, y_ + dy * pos / dist);
            dualNext_ = pos - dist;
        }
    } else speed_.segment(pen.ms, 0, [](float) {});
    x_ = x;
    y_ = y;
    p_ = pressure;
    pen_ = penLast_ = pen;
    return flushed(dirty);
}

namespace {
// Pointes fines tournées mesurées par PhotoCraft (measured_thin_tip) : 4, 5, 6, 7 et 9 pixels à 30° et 25 %, 5 à 45° et 50 %
bool measuredThinTip(float size, float roundness, float angle)
{
    const auto near = [](float a, float b) { return std::abs(a - b) < 1e-3f; };
    const float deg = angle * 180 / std::numbers::pi_v<float>;
    if (near(deg, 45) && near(roundness, 0.5f)) return near(size, 5);
    return near(deg, 30) && near(roundness, 0.25f) && (near(size, 4) || near(size, 5) || near(size, 6) || near(size, 7) || near(size, 9));
}
} // namespace

void BrushStroke::setDabColor(std::function<Rgba8(float cx, float cy)> color, ExactDabColor exact)
{
    exactDab_ = std::move(exact);
    dabColor_ = std::move(color);
    work_ = base_;
}

Rect BrushStroke::touched() const
{
    Rect r;
    const auto add = [&](const BrushPass& pass) {
        for (const auto& [key, c] : pass.cov_)
            if (c) r = r.united({tileKeyX(key) * kTile + layer_.x, tileKeyY(key) * kTile + layer_.y, kTile, kTile});
    };
    add(*this);
    for (const BrushPass& copy : copies_) add(copy);
    return r;
}

float BrushStroke::covered(int x, int y) const
{
    const int lx = x - layer_.x, ly = y - layer_.y, tx = floorDiv(lx, kTile), ty = floorDiv(ly, kTile);
    uint16_t strongest = 0;
    const auto add = [&](const BrushPass& pass) {
        const auto it = pass.cov_.find(tileKey(tx, ty));
        if (it != pass.cov_.end() && it->second)
            strongest = std::max(strongest, (*it->second)[static_cast<size_t>(ly - ty * kTile) * kTile + static_cast<size_t>(lx - tx * kTile)]);
    };
    add(*this);
    for (const BrushPass& copy : copies_) add(copy);
    if (strongest == 0) return 0;
    const unsigned sel = selection_.empty() ? 255u : selection_.at(x, y);
    const float k = static_cast<float>(strongest) / 65535.0f *
                    std::clamp(s_.opacity, 0.0f, 1.0f) * static_cast<float>(sel) / 255.0f;
    if (s_.selectionSwitch) {
        const float whole = static_cast<float>(strongest) / 65535.0f;
        if (*s_.selectionSwitch * static_cast<float>(sel) / 255.0f < 0.5f) return 0;
        return s_.opacitySwitch ? (whole < 0.5f ? 0.0f : 1.0f) : whole;
    }
    if (s_.opacitySwitch) return k < 0.5f ? 0.0f : 1.0f;
    if (s_.mode == BlendMode::Dissolve) return brushNoise(x, y, s_.seed) < k ? 1.0f : 0.0f;
    return k;
}

// Un pixel du calque de départ, peint à la couverture k du trait (PhotoCraft, Stroke::composite)
void BrushStroke::paintExact(float* px, int x, int y, float k, const PaintColor& color)
{
    const auto n = static_cast<size_t>(exact_->format.channels());
    if (erase_) {
        px[n - 1] *= 1 - k;
        if (px[n - 1] <= 0) std::fill_n(px, n, 0.f);
    } else if (replace_ && source_ && !preserve_ && (s_.mode == BlendMode::Normal || s_.mode == BlendMode::Dissolve)) {
        mixPixel(*exact_, px, color.native.data(), k);
    } else if (replace_ && source_ && s_.mode == BlendMode::Dissolve) {
        // Verrouiller la transparence : un pixel tiré prend la couleur entière de l'état source, même en partie transparent, et
        // garde son alpha ; un dosage donnerait une couleur de plus que celles des deux images (PhotoCraft #19483)
        if (color.native[n - 1] > 0) std::copy_n(color.native.data(), n - 1, px);
    } else if (channelMultiply_ && s_.mode == BlendMode::Multiply) {
        paintPixelMultiply(*exact_, px, color, k, preserve_, componentLevel_ != nullptr);
    } else {
        // Sous la pleine force, les huit modes à règle de Fond dosent la couleur avant la fusion ; un document 32 bits, et
        // Différence en 16 bits, estompent la fusion finie (PhotoCraft #31888, #34331)
        const bool fades = exact_->format.sample == SampleType::F32 || (exact_->format.sample == SampleType::U16 && s_.mode == BlendMode::Difference);
        if (k < 1 && fillIsSpecial(s_.mode) && !fades) paintPixelFill(*exact_, px, color, k, s_.mode, preserve_, PaintMix::Brush);
        else paintPixel(*exact_, px, color, k, s_.mode, preserve_, PaintMix::Brush);
    }
    // Même bruit d'un demi-niveau que le trait RVB, en 8 bits par couche seulement
    if (exact_->format.sample == SampleType::U8 && !s_.aliased && !s_.square && px[n - 1] > 0) {
        const float d = (brushNoise(x, y, 0x646974686572ull ^ s_.seed) - 0.5f) / 255;
        for (size_t i = 0; i < n; ++i) px[i] = std::clamp(px[i] + d, 0.0f, 1.0f);
    }
}

// Une tuile du calque pendant sa peinture : ses pixels au début du trait, et sa copie modifiable, demandée à la première écriture
struct BrushStroke::TilePaint {
    TilePaint(BrushStroke& s, int x, int y, std::mutex* creation = nullptr) : tx(x), ty(y), base(s.base_.tile(x, y)), lock(creation)
    {
        const Rgba8 f = s.base_.fillValue();
        outside = {f.r, f.g, f.b, f.a};
        for (size_t i = 0; i < s.copies_.size(); ++i) {
            // Dans l'ordre des passages : le trait, rangé à la place de la copie qui avance, puis les copies
            const bool own = s.pass_ > 0;
            const BrushPass& pass = !own ? s.copies_[i] : i == 0 ? s.copies_[s.pass_ - 1] : s.copies_[i <= s.pass_ - 1 ? i - 1 : i];
            const auto at = [key = tileKey(x, y)](const auto& tiles) {
                const auto it = tiles.find(key);
                return it != tiles.end() && it->second ? &*it->second : nullptr;
            };
            const Other o{at(pass.cov_), at(pass.depth_), at(pass.dualCov_), at(pass.mix_)};
            if (!o.cov && !o.dual) continue;
            if (i < s.pass_) ++before;
            others.push_back(o);
        }
        if (!s.exact_) return;
        std::shared_ptr<const NativePixels>& b = own(s.exactBase_);
        if (!b) b = nativeOf(s.base_, x, y, *s.exact_);
        exactBase = b.get();
    }
    // Ce que des tables par tuile du trait gardent de celle-ci, créé s'il manque ; seule la recherche attend les autres fils
    template <class T> T& own(std::unordered_map<uint64_t, T>& tiles)
    {
        const auto held = locked();
        return tiles[tileKey(tx, ty)];
    }
    std::unique_lock<std::mutex> locked() const { return lock ? std::unique_lock(*lock) : std::unique_lock<std::mutex>(); }
    Tile* writable(TileBuffer& b)
    {
        std::shared_ptr<Tile>* slot;
        {
            const auto held = locked();
            slot = &b.slot(tx, ty);
        }
        return &b.open(*slot);
    }
    const uint8_t* under(int lx, int ly)
    {
        if (!base) return outside.data();
        if (!base->gray) return base->at(lx, ly);
        // Masque au repos ; un trait sur l'image 8 bits n'en rencontre pas d'autre profondeur
        if (base->gray->bytes == 1) outside[0] = base->gray->v[static_cast<size_t>(ly) * kTile + static_cast<size_t>(lx)];
        else base->gray->read8(lx, ly, 1, outside.data());
        outside[1] = outside[2] = outside[0];
        return outside.data();
    }
    uint8_t* pixel(BrushStroke& s, int lx, int ly)
    {
        if (!out) out = writable(s.layer_.pixels);
        return out->at(lx, ly);
    }
    void set(BrushStroke& s, int lx, int ly, const float* px)
    {
        if (!writer) writer.emplace(s.layer_.pixels, *s.exact_, tx, ty, lock);
        writer->set(lx, ly, px);
    }

    // Ce que les autres passages d'un trait symétrique ont couvert dans la tuile, dans l'ordre ; les before premiers viennent
    // avant celui qui avance
    struct Other {
        const Coverage *cov, *depth, *dual;
        const std::vector<float>* mix;
    };
    std::vector<Other> others;
    size_t before = 0;
    // Pixel i : c et depth, ceux du passage qui avance, deviennent les plus forts de tous ; à égalité, le premier passage
    // l'emporte. Rend le passage dont la couleur reste, rien : celui qui avance
    const Other* strongest(size_t i, uint16_t& c, uint16_t& depth) const
    {
        const Other* winner = nullptr;
        for (size_t n = 0; n < others.size(); ++n) {
            const Other& o = others[n];
            if (o.depth) depth = std::max(depth, (*o.depth)[i]);
            if (!o.cov) continue;
            const uint16_t v = (*o.cov)[i];
            if (v > c || (v == c && v > 0 && n < before && !winner)) c = v, winner = &o;
        }
        return winner;
    }

    int tx, ty;
    const Tile* base; // absente : valeur de remplissage (transparent, ou gris d'un masque)
    std::array<uint8_t, 4> outside;
    Tile* out = nullptr;
    std::optional<NativeTileWriter> writer;
    const NativePixels* exactBase = nullptr;
    std::mutex* lock = nullptr; // tuiles peintes en parallèle : leur création se fait une à la fois
};

// La couleur des tampons qui suivent, dans les couches du document (la Dynamique de la couleur en change à chaque tampon)
void BrushStroke::convertColor(const ToolColor& color)
{
    if (!exact_ || (painted_ && *painted_ == color)) return;
    painted_ = color;
    paint_ = dabPaint(*exact_, color);
    if (picked_ && color == color_) {
        std::copy_n(picked_->begin(), exact_->format.colors(), paint_.native.begin());
        paint_.picked = true;
    }
    if (componentLevel_ && (s_.mode == BlendMode::Normal || s_.mode == BlendMode::Dissolve || (channelMultiply_ && s_.mode == BlendMode::Multiply)))
        if (const std::optional<float> level = componentLevel_(color)) std::fill_n(paint_.native.begin(), exact_->format.colors(), *level);
    if (lab8_ && s_.mode == BlendMode::Normal && !mixing_) lab8Levels(*exact_, paint_);
}

// Un tampon de couleur, de force value, par-dessus les précédents. Leur force est la couverture d'avant le plafond : le
// mélange ne dépend pas de l'opacité et ne saute pas au plafond (PhotoCraft, DabValues::tile).
void BrushStroke::mixColor(float* under, const ToolColor& color, float covered, float value, float ceiling)
{
    float k = 1;
    if (covered > 0) {
        const float below = ceiling > covered ? covered / ceiling : 1.0f, w = ceiling > covered ? value : value * ceiling / covered;
        const float sum = w + below * (1 - w);
        k = sum > 0 ? w / sum : 0.0f;
    }
    const auto blend = [&](const float* to, int n) {
        for (int i = 0; i < n; ++i, ++under) *under += (to[i] - *under) * k;
    };
    if (!exact_) {
        const float c[4] = {static_cast<float>(color.r), static_cast<float>(color.g), static_cast<float>(color.b), static_cast<float>(color.a)};
        return blend(c, 4);
    }
    blend(paint_.rgba.data(), 4);
    blend(paint_.native.data(), 5);
}

inline void BrushStroke::compose(TilePaint& t, int x, int y, float k, unsigned sel, const ToolColor& color, const float* mixed)
{
    const int docX = x + layer_.x, docY = y + layer_.y, lx = x - t.tx * kTile, ly = y - t.ty * kTile;
    if (strokeTexture_) k = textureCombine(s_.texture.mode, k, texture_->at(docX, docY), std::clamp(s_.texture.depth, 0.0f, 1.0f), plainTip_);
    if (s_.selectionSwitch) k = *s_.selectionSwitch * static_cast<float>(sel) / 255.0f < 0.5f ? 0.0f : k;
    else k = k * opacity_ * static_cast<float>(sel) / 255.0f;
    if (s_.opacitySwitch) k = k < 0.5f ? 0.0f : 1.0f;
    const bool dissolve = !erase_ && s_.mode == BlendMode::Dissolve; // Fondu : des pixels entiers, tirés par trait
    if (dissolve) k = brushNoise(docX, docY, s_.seed) < k ? 1.0f : 0.0f;
    // Encre d'un ton direct : une fusion la lit comme un ton ; ailleurs, un ton devient de l'encre
    const bool tone = ink_ && !erase_ && s_.mode != BlendMode::Normal && !dissolve;
    const bool turned = ink_ && tone != (toneSource_ && (source_ || mixed)); // la couleur à poser
    if (exact_) {
        std::array<float, 5> px{};
        const auto turn = [n = static_cast<size_t>(exact_->format.colors())](float* v) {
            for (size_t i = 0; i < n; ++i) v[i] = 1 - v[i];
        };
        if (t.exactBase) {
            const uint8_t* from = t.exactBase->at(lx, ly);
            for (int n = 0; n < exact_->format.channels(); ++n) px[static_cast<size_t>(n)] = readSample(from, exact_->format.sample, n);
        }
        if (k > 0) {
            PaintColor own;
            if (source_) {
                source_.read(*exact_, docX, docY, own.native.data()); // le pinceau ne lit que les couches
            } else if (mixed) {
                std::copy_n(mixed, 4, own.rgba.begin());
                std::copy_n(mixed + 4, 5, own.native.begin());
            }
            if (turned) {
                if (!source_ && !mixed) own = paint_;
                turn(own.native.data());
                for (size_t c = 0; c < 3; ++c) own.rgba[c] = 1 - own.rgba[c];
            }
            if (tone) turn(px.data());
            paintExact(px.data(), docX, docY, std::min(k, 1.0f), source_ || mixed || turned ? own : paint_);
            if (tone) turn(px.data());
        }
        t.set(*this, lx, ly, px.data());
        return;
    }
    uint8_t* px = t.pixel(*this, lx, ly);
    const uint8_t* bp = t.under(lx, ly);
    if (k <= 0) {
        std::memcpy(px, bp, 4);
        return;
    }
    const auto turn = [](uint8_t* v) {
        for (int c = 0; c < 3; ++c) v[c] = static_cast<uint8_t>(255 - v[c]);
    };
    std::array<uint8_t, 4> under{};
    if (tone) {
        std::memcpy(under.data(), bp, 4);
        turn(under.data());
        bp = under.data();
    }
    // Tramage de l'arrondi à 8 bits (PhotoCraft, dither8) : un bruit d'un demi-niveau au plus, propre à
    // chaque trait ; une valeur entière reste exacte
    constexpr uint64_t kDitherSalt = 0x646974686572ull;
    const float noise = s_.aliased || s_.square ? 0.0f : std::clamp(brushNoise(docX, docY, kDitherSalt ^ s_.seed) - 0.5f, -0.499f, 0.499f);
    const auto to8 = [noise](float v) { return static_cast<uint8_t>(std::clamp(v + noise + 0.5f, 0.0f, 255.0f)); };
    // Vers q (prémultiplié, 0 à 255) selon w
    const auto mixTo = [&](const float q[4], float w) {
        for (int n = 0; n < 4; ++n) px[n] = to8(static_cast<float>(bp[n]) + (q[n] - static_cast<float>(bp[n])) * w);
    };
    Rgba8 col = color;
    if (mixed) {
        const auto round8 = [](float v) { return static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f)); };
        col = {round8(mixed[0]), round8(mixed[1]), round8(mixed[2]), round8(mixed[3])};
    }
    if (source_) {
        // Couleur de la source, en alpha droit
        const Rgba8 p = source_(docX, docY);
        const auto straight = [&p](uint8_t v) { return p.a ? static_cast<uint8_t>(std::min(255, (v * 255 + p.a / 2) / p.a)) : uint8_t(0); };
        col = {straight(p.r), straight(p.g), straight(p.b), p.a};
    }
    if (turned) col = {static_cast<uint8_t>(255 - col.r), static_cast<uint8_t>(255 - col.g), static_cast<uint8_t>(255 - col.b), col.a};
    if (!erase_ && s_.mode != BlendMode::Normal && !dissolve) {
        if (k < 1 && fillIsSpecial(s_.mode)) { // la force du trait entre dans la fusion, comme le Fond d'un calque (PhotoCraft #31888)
            const uint8_t whole[4] = {mul255(col.r, col.a), mul255(col.g, col.a), mul255(col.b, col.a), col.a};
            std::memcpy(px, bp, 4);
            blendPixelFill(px, whole, std::clamp(k + noise / 255, 0.0f, 1.0f), s_.mode, preserve_);
            if (tone) turn(px);
            return;
        }
        // Autre mode : la couleur, à la couverture du trait, fusionnée sur le calque d'origine
        const unsigned sa = mul255(col.a, to8(k * 255));
        const uint8_t src[4] = {static_cast<uint8_t>(mul255(col.r, sa)), static_cast<uint8_t>(mul255(col.g, sa)),
                                static_cast<uint8_t>(mul255(col.b, sa)), static_cast<uint8_t>(sa)};
        std::memcpy(px, bp, 4);
        (preserve_ ? blendRowKeep : blendRow)(px, src, 1, 255, s_.mode, docX, docY);
        if (tone) turn(px);
    } else if (preserve_) {
        // La couleur à l'alpha du pixel, mélangée selon la couverture ; l'alpha ne change pas
        // Une source transparente ne peint rien ; Fondu avec la Forme d'historique prend sa couleur entière (PhotoCraft #19483)
        const float kk = !source_ ? k : dissolve && replace_ ? (col.a ? k : 0.0f) : k * static_cast<float>(col.a) / 255.0f;
        const float ba = static_cast<float>(bp[3]) / 255.0f;
        mixTo(std::array<float, 4>{static_cast<float>(col.r) * ba, static_cast<float>(col.g) * ba, static_cast<float>(col.b) * ba, static_cast<float>(bp[3])}.data(), kk);
        px[3] = bp[3];
    } else if (erase_) {
        mixTo(std::array<float, 4>{}.data(), k);
    } else if (replace_ && source_) {
        // Vers la source, en prémultiplié
        const Rgba8 p = source_(docX, docY);
        mixTo(std::array<float, 4>{static_cast<float>(p.r), static_cast<float>(p.g), static_cast<float>(p.b), static_cast<float>(p.a)}.data(), k);
    } else {
        mixTo(std::array<float, 4>{static_cast<float>(col.r), static_cast<float>(col.g), static_cast<float>(col.b), 255.0f}.data(),
              k * static_cast<float>(col.a) / 255.0f);
    }
}

namespace {
// Tampon fin de la Gomme à faible pression (BrushStroke::fineEraserDab)
struct FineTip {
    float cx, cy, core, shoulder;
    float at(int x, int y) const
    {
        const float d = std::hypot(static_cast<float>(x) + 0.5f - cx, static_cast<float>(y) + 0.5f - cy);
        const float t = std::min(std::max(d - core, 0.0f) / shoulder, 1.0f), a = 1 - t * t;
        return a * a;
    }
    Rect box() const
    {
        const float e = core + shoulder;
        const int x0 = static_cast<int>(std::floor(cx - e)), y0 = static_cast<int>(std::floor(cy - e));
        return {x0, y0, static_cast<int>(std::ceil(cx + e)) - x0, static_cast<int>(std::ceil(cy + e)) - y0};
    }
};
} // namespace

// Le cas courant, avec le moins à décider par pixel : bord doux, 8 bits, mode Normal ou gomme. Mêmes valeurs que compose.
template<bool wet, class Tip>
void BrushStroke::plainRows(TilePaint& t, Rect part, const Tip& shared, float flow, float top, const ToolColor& color)
{
    const int ox = layer_.x, oy = layer_.y;
    const bool masked = !selection_.empty();
    const float q[4] = {erase_ ? 0.0f : color.r, erase_ ? 0.0f : color.g, erase_ ? 0.0f : color.b, erase_ ? 0.0f : 255.0f};
    const float strength = erase_ ? 1.0f : static_cast<float>(color.a) / 255.0f, opacity = opacity_;
    const uint64_t seed = 0x646974686572ull ^ s_.seed;
    const bool measured = wetMeasured_;
    Coverage *cov = nullptr, *depth = nullptr;
    const auto coverage = [&](auto& tiles) { return &t.own(tiles).own(); };
    const Tip tip = shared; // copie locale : rien d'autre ne peut la changer pendant la boucle
    for (int y = part.y; y < part.bottom(); ++y)
        for (int x = part.x; x < part.right(); ++x) {
            float a;
            if constexpr (std::is_same_v<Tip, RoundTip>) a = tip.value(x + ox, y + oy);
            else a = tip.at(x + ox, y + oy);
            if (a <= 0) continue;
            const unsigned sel = masked ? selection_.at(x + ox, y + oy) : 255u;
            if (sel == 0) continue;
            if (!cov) {
                cov = coverage(cov_);
                if (wet) depth = coverage(depth_);
            }
            const int lx = x - t.tx * kTile, ly = y - t.ty * kTile;
            const size_t i = static_cast<size_t>(ly) * kTile + static_cast<size_t>(lx);
            uint16_t& c = (*cov)[i];
            bool deeper = false;
            if constexpr (wet) {
                float inside = a;
                if constexpr (std::is_same_v<Tip, RoundTip>) inside = 1 - tip.depth(x + ox, y + oy);
                const auto now = static_cast<uint16_t>(std::clamp(inside, 0.0f, 1.0f) * 65535 + 0.5f);
                deeper = now > (*depth)[i];
                if (deeper) (*depth)[i] = now;
            }
            if (c >= top && !deeper) continue;
            uint16_t nc = c;
            if constexpr (std::is_same_v<Tip, FineTip>) nc = std::max(c, static_cast<uint16_t>(top * a + 0.5f)); // le plus fort des tampons
            else if (c < top) nc = static_cast<uint16_t>(c + (top - c) * a * flow + 0.5f);
            if (nc == c && !deeper) continue;
            c = nc;
            uint16_t most = c, deepest = 0;
            if constexpr (wet) deepest = (*depth)[i];
            if (!t.others.empty()) t.strongest(i, most, deepest);
            float k = static_cast<float>(most) / 65535.0f;
            if constexpr (wet) k = wetCoverage(k, 1 - static_cast<float>(deepest) / 65535.0f, measured);
            k = k * opacity * static_cast<float>(sel) / 255.0f * strength;
            const float noise = std::clamp(brushNoise(x + ox, y + oy, seed) - 0.5f, -0.499f, 0.499f) + 0.5f;
            uint8_t* px = t.pixel(*this, lx, ly);
            const uint8_t* bp = t.under(lx, ly);
            for (int n = 0; n < 4; ++n) px[n] = static_cast<uint8_t>(std::clamp(static_cast<float>(bp[n]) + (q[n] - static_cast<float>(bp[n])) * k + noise, 0.0f, 255.0f));
        }
}

namespace {
constexpr int64_t kParallelDab = 256 * 256; // pixels : en dessous, lancer des fils coûte plus que peindre
} // namespace

// Couverture de la seconde pointe : ni bruit, ni texture, ni bord net du Crayon
void BrushStroke::dualDab(const Dab& d)
{
    const DualBrush& b = s_.dualBrush;
    const RoundTip round(d.x, d.y, d.radius, b.hardness, d.angle, d.roundness);
    std::optional<SampledTip> bitmap;
    if (b.tip) bitmap.emplace(*b.tip, d.x, d.y, d.radius, d.roundness, TipFrame(d.angle, d.flipX, d.flipY, {}), false);
    const Rect local = (bitmap ? bitmap->box() : round.box()).intersected(clip_).translated(-layer_.x, -layer_.y);
    if (local.empty()) return;
    std::mutex creation; // des tables par tuile : seule la recherche attend les autres fils
    const auto paintTile = [&](int tx, int ty) {
        const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
        const uint64_t key = tileKey(tx, ty);
        std::unique_lock held(creation);
        auto& place = dualCov_[key];
        Rect& r = dualDirty_[key];
        held.unlock();
        Coverage& cov = place.own();
        for (int y = part.y; y < part.bottom(); ++y)
            for (int x = part.x; x < part.right(); ++x) {
                const float a = bitmap ? bitmap->at(x + layer_.x, y + layer_.y) : round.at(x + layer_.x, y + layer_.y);
                if (a <= 0) continue;
                uint16_t& c = cov[static_cast<size_t>(y - ty * kTile) * kTile + static_cast<size_t>(x - tx * kTile)];
                c = static_cast<uint16_t>(c + (65535.0f - c) * a + 0.5f);
            }
        r = r.united(part);
    };
    const int tx0 = floorDiv(local.x, kTile), ty0 = floorDiv(local.y, kTile), columns = floorDiv(local.right() - 1, kTile) - tx0 + 1;
    const auto count = static_cast<size_t>(columns) * static_cast<size_t>(floorDiv(local.bottom() - 1, kTile) - ty0 + 1);
    const auto tile = [&](size_t i) { paintTile(tx0 + static_cast<int>(i) % columns, ty0 + static_cast<int>(i) / columns); };
    if (static_cast<int64_t>(local.w) * local.h >= kParallelDab) parallelFor(count, tile);
    else
        for (size_t i = 0; i < count; ++i) tile(i);
}

// Recompose ce que les deux pointes ont touché depuis la dernière fois
Rect BrushStroke::flushDual()
{
    const ToolColor color = strokeColor_.value_or(color_);
    if (!dualDirty_.empty() && !source_ && !mixing_) convertColor(color);
    std::vector<std::pair<uint64_t, Rect>> tiles(dualDirty_.begin(), dualDirty_.end());
    int64_t pixels = 0;
    for (const auto& [key, part] : tiles) pixels += static_cast<int64_t>(part.w) * part.h;
    // Chaque tuile ne dépend que d'elle-même, comme dans dab
    const bool shared = pixels >= kParallelDab && (!source_ || source_.concurrent());
    std::mutex creation;
    const auto flush = [&](size_t which) {
        const uint64_t key = tiles[which].first;
        const Rect part = std::exchange(tiles[which].second, Rect{}); // rendue si la tuile est peinte
        const auto cov = cov_.find(key);
        const int tx = floorDiv(part.x, kTile), ty = floorDiv(part.y, kTile);
        const auto second = dualCov_.find(key), depth = depth_.find(key);
        const auto mix = mix_.find(key);
        const size_t channels = exact_ ? 9 : 4;
        TilePaint paint(*this, tx, ty, shared ? &creation : nullptr);
        const bool any = cov != cov_.end() && cov->second;
        if (!any && paint.others.empty()) return; // la seconde pointe seule ne peint rien
        for (int y = part.y; y < part.bottom(); ++y)
            for (int x = part.x; x < part.right(); ++x) {
                const size_t i = static_cast<size_t>(y - ty * kTile) * kTile + static_cast<size_t>(x - tx * kTile);
                uint16_t c = any ? (*cov->second)[i] : uint16_t(0), deepest = depth == depth_.end() ? uint16_t(0) : (*depth->second)[i];
                uint16_t two = second == dualCov_.end() ? uint16_t(0) : (*second->second)[i];
                const TilePaint::Other* other = paint.strongest(i, c, deepest);
                for (const TilePaint::Other& o : paint.others)
                    if (o.dual) two = std::max(two, (*o.dual)[i]);
                if (c == 0) continue;
                float k = static_cast<float>(c) / 65535.0f;
                if (s_.wetEdges) k = wetCoverage(k, 1 - static_cast<float>(deepest) / 65535.0f, wetMeasured_);
                const float t = static_cast<float>(two) / 65535.0f;
                const auto combine = [&](float v) { return dualMeasured_ ? dualCombine(s_.dualBrush.mode, v, t) : maskCombine(s_.dualBrush.mode, v, t, 1); };
                // Le Crayon peint un pixel ou le laisse : les deux formes sont coupées ensemble à la moitié, et le pixel peint
                // garde la force du trait (PhotoCraft #33045)
                if (!s_.aliased) k = combine(k);
                else if (combine(1) < 0.5f) k = 0;
                const unsigned sel = selection_.empty() ? 255u : selection_.at(x + layer_.x, y + layer_.y);
                const std::vector<float>* colors = other ? other->mix : mix == mix_.end() ? nullptr : &*mix->second;
                compose(paint, x, y, k, sel, color, colors ? &(*colors)[i * channels] : nullptr);
            }
        tiles[which].second = part;
    };
    if (shared) parallelFor(tiles.size(), flush);
    else
        for (size_t i = 0; i < tiles.size(); ++i) flush(i);
    Rect dirty;
    for (const auto& [key, part] : tiles)
        if (!part.empty()) dirty = dirty.united(part.translated(layer_.x, layer_.y));
    dualDirty_.clear();
    return dirty;
}

Rect BrushStroke::dab(const Dab& dd)
{
    const Rgba8 single = dabColor_ ? dabColor_(dd.x, dd.y) : Rgba8{};
    PaintColor singleExact = exact_ && dabColor_ ? PaintColor::fromProxy(*exact_, single) : PaintColor{};
    if (exact_ && dabColor_ && exactDab_) exactDab_(dd.x, dd.y, singleExact.native.data());
    float cx = dd.x, cy = dd.y;
    float r = dd.radius;
    float flow = dd.flow;
    // Plafond du tampon (Transfert) : la couverture monte vers lui, sans le dépasser
    const float ceiling = std::clamp(dd.opacity, 0.0f, 1.0f);
    const bool sampled = !s_.square && s_.tip;
    const TipFrame frame(dd.angle, dd.flipX, dd.flipY, dd.projection);
    // Carré de la gomme Pavé, en pixels entiers du document
    double bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
    if (s_.square) {
        // Au-delà de 1600 %, un pavé de moins d'un pixel ne couvre que là où ses deux bords s'arrondissent à part (#28498)
        const double e = std::max(1.0 / 16, static_cast<double>(s_.size)), least = e < 1 ? 0 : 1;
        // À 33,33 % : 23 pixels de part et d'autre du pixel sous le milieu du pixel d'écran, 1,5 pixel après le point
        const bool third = s_.size == kBlockEdgeAtOneThird;
        const double before = third ? 22 : e * 7 / 16, after = third ? 25 : e * 9 / 16;
        const auto span = [before, after, least](double v, double& lo, double& hi) {
            lo = std::floor(v - before + 0.5);
            hi = std::max(std::floor(v + after + 0.5), lo + least);
        };
        span(cx, bx0, bx1);
        span(cy, by0, by1);
        r = static_cast<float>(e);
        flow = 1;
    } else if (s_.aliased) {
        // Centre sur la grille : au milieu d'un pixel pour un diamètre impair, sur un coin pour un pair ; une ellipse
        // élargie par la largeur minimale se cale séparément sur chaque côté de sa boîte (aliased_dab_center)
        float w = 2 * r, h = 2 * r;
        if ((dd.enlarged || dd.tall) && dd.roundness != 1 && !dd.projection.active()) {
            const float k = std::min(std::max(dd.roundness, 0.5f / r), dd.tall ? 3.0f : 1.0f);
            w = 2 * r * std::hypot(frame.cs(), k * frame.sn());
            h = 2 * r * std::hypot(frame.sn(), k * frame.cs());
        }
        cx = std::lround(std::max(w, 1.0f)) % 2 == 1 ? gridCell(cx, 0.5) : gridCell(cx, 0);
        cy = std::lround(std::max(h, 1.0f)) % 2 == 1 ? gridCell(cy, 0.5) : gridCell(cy, 0);
        flow = 1;
    }
    // Axes d'une pointe nette : 2 et 3 pixels restent ronds, une ellipse garde au moins un pixel de large (dab_axes) ;
    // les pointes fines mesurées par PhotoCraft gardent 3 pixels sur leur petit axe
    const long across = std::lround(2 * r);
    const bool tiny = s_.aliased && !sampled && across >= 2 && across <= 3;
    const float ro = tiny ? 1.0f : std::min(std::max(dd.roundness, 0.5f / r), 1.0f);
    float rm = tiny ? r : std::max(r * ro, 0.5f);
    const bool thin = s_.aliased && !sampled && !dd.tall && ro < 1 && r > 1.5f && r * ro < 1.5f && measuredThinTip(2 * r, dd.roundness, dd.angle);
    const bool plainPencil = s_.aliased && !sampled && !s_.square && dd.roundness >= 1 && dd.angle == 0 && !dd.pressureSized && !dd.enlarged && !dd.projection.active();
    // Crayon en 32 bits RVB ou gris : aux diamètres mesurés, un disque au rayon plus court de 2,5 pixels ; 2 et 4 pixels ne peignent
    // rien (PhotoCraft #17560)
    if (plainPencil && exact_ && exact_->format.sample == SampleType::F32 && (exact_->format.mode == ColorMode::Rgb || exact_->format.mode == ColorMode::Grayscale))
        for (const float measured : {1.0f, 2.0f, 3.0f, 4.0f, 9.0f, 13.0f, 21.0f, 50.0f})
            if (std::abs(2 * r - measured) < 1e-3f) {
                rm = std::max(r - 2.5f, 0.0f);
                break;
            }
    const auto* rim = plainPencil ? pencilRim(exact_.get(), 2 * r, s_.hardness) : nullptr;
    const bool fine = dd.shoulder > 0;
    const FineTip fineTip{cx, cy, dd.core, dd.shoulder};
    RoundTip round(cx, cy, r, s_.hardness, dd.angle, dd.roundness, erase_ && s_.buildUp, dd.projection);
    if (!dd.tall && !dual_ && onePixelTip(s_)) round.makeSquare();
    std::optional<SampledTip> bitmap;
    if (sampled)
        bitmap.emplace(*s_.tip, cx, cy, std::max(r, 0.5f), dd.roundness, frame,
                       measuredTip_ && dd.angle == 0 && dd.roundness == 1 && !dd.flipX && !dd.flipY && !dd.projection.active());

    // Zone du tampon dans le document, puis dans le calque (qui a sa propre position)
    const float reach = std::max(r, 1.5f);
    const bool soft = !sampled && !s_.square && !s_.aliased;
    const bool tipTexture = texture_ && s_.texture.eachTip;
    const bool noisy = s_.noise, wet = s_.wetEdges, mixing = mixing_, dual = dual_;
    const float opacity = opacity_;
    const bool plain = !s_.square && !s_.aliased && !exact_ && !dabColor_ && !noisy && !mixing && !dual && !texture_ && !preserve_ && !s_.opacitySwitch && !s_.selectionSwitch &&
                       (erase_ || (s_.mode == BlendMode::Normal && !source_));
    const Rect box = (fine ? fineTip.box() : sampled ? bitmap->box() : soft ? round.box() : Rect{static_cast<int>(std::floor(cx - reach - 1)), static_cast<int>(std::floor(cy - reach - 1)),
                          static_cast<int>(std::ceil(2 * reach + 3)), static_cast<int>(std::ceil(2 * reach + 3))})
                         .intersected(clip_);
    if (box.empty() || flow <= 0 || opacity <= 0) return {};
    const bool masked = !selection_.empty();
    const auto switched = [on = s_.opacitySwitch](float k) { return !on ? k : k < 0.5f ? 0.0f : 1.0f; };
    const int ox = layer_.x, oy = layer_.y;
    const Rect local = box.translated(-ox, -oy);

    if (!dabColor_ && !source_) convertColor(dd.color);
    const auto paintTile = [&](int tx, int ty, std::mutex* creation) {
        const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
        Coverage *cov = nullptr, *deep = nullptr; // cherchée à la première couverture seulement
        TilePaint paint(*this, tx, ty, creation);
        const bool exact = exact_ != nullptr;
        if (plain) {
            const auto rows = [&](const auto& tip) {
                if (wet) plainRows<true>(paint, part, tip, flow, 65535.0f * ceiling, dd.color);
                else plainRows<false>(paint, part, tip, flow, 65535.0f * ceiling, dd.color);
            };
            if (fine) rows(fineTip);
            else if (bitmap) rows(*bitmap);
            else rows(round);
            return;
        }
        bool covered = false; // Forme double : la tuile est à recomposer
        std::vector<float>*mix = nullptr, *work = nullptr;
        Tile* dabs = nullptr; // Impressionniste : la tuile de work_

        for (int y = part.y; y < part.bottom(); ++y) {
            const float fy = static_cast<float>(y + oy) + 0.5f - cy;
            for (int x = part.x; x < part.right(); ++x) {
                const float fx = static_cast<float>(x + ox) + 0.5f - cx;
                float a, raw = 0;
                if (fine) {
                    a = fineTip.at(x + ox, y + oy);
                    if (a <= 0) continue;
                } else if (sampled) {
                    a = raw = bitmap->at(x + ox, y + oy);
                    if (s_.aliased) a = a >= 0.5f ? 1.0f : 0.0f;
                    if (a <= 0) continue;
                } else if (s_.square) {
                    const double px = x + ox, py = y + oy;
                    if (px < bx0 || px >= bx1 || py < by0 || py >= by1) continue;
                    a = 1;
                } else if (rim) {
                    if (!rim->covers(fx, fy)) continue;
                    a = 1;
                } else if (s_.aliased) {
                    // Tout ou rien : le centre du pixel dans la pointe
                    float u, v;
                    frame.map(fx, fy, u, v);
                    if (thin ? (u / r) * (u / r) + (v / 1.5f) * (v / 1.5f) > 1 : std::sqrt(u * ro * u * ro + v * v) > rm) continue;
                    a = 1;
                } else {
                    a = round.value(x + ox, y + oy);
                    if (a <= 0) continue;
                }
                if (noisy && a < 1) {
                    // Bruit : un grain léger et sans biais, plutôt qu'un tramage presque binaire
                    constexpr uint64_t kNoiseSalt = 0x006E6F697365ull;
                    const float hard = brushNoise(x + ox, y + oy, kNoiseSalt ^ s_.seed) < a ? 1.0f : 0.0f;
                    a += (hard - a) * 0.15f;
                }
                if (tipTexture) {
                    a = textureCombine(s_.texture.mode, a, texture_->at(x + ox, y + oy), dd.depth, plainTip_);
                    if (a <= 0) continue;
                }
                const unsigned sel = masked ? selection_.at(x + ox, y + oy) : 255u;
                if (sel == 0) continue;

                if (dabColor_) {
                    const int lx = x - tx * kTile, ly = y - ty * kTile;
                    const float k = std::min(a * flow, ceiling);
                    if (k <= 0 || single.a == 0) continue;
                    if (exact) {
                        const auto n = static_cast<size_t>(exact_->format.channels());
                        if (!work) work = &paint.own(exactWork_).own();
                        std::vector<float>& t = *work;
                        if (t.empty()) {
                            t.resize(static_cast<size_t>(kTile) * kTile * n);
                            readNative(base_, *exact_, {tx * kTile, ty * kTile, kTile, kTile}, t.data());
                        }
                        float* at = &t[(static_cast<size_t>(ly) * kTile + static_cast<size_t>(lx)) * n];
                        paintPixel(*exact_, at, singleExact, k, s_.mode, preserve_, PaintMix::Brush);
                        std::array<float, 5> px{};
                        if (paint.exactBase)
                            for (size_t i = 0; i < n; ++i) px[i] = readSample(paint.exactBase->at(lx, ly), exact_->format.sample, static_cast<int>(i));
                        mixPixel(*exact_, px.data(), at, switched(opacity * static_cast<float>(sel) / 255.0f));
                        paint.set(*this, lx, ly, px.data());
                        continue;
                    }
                    if (!dabs) dabs = paint.writable(work_);
                    uint8_t* work = dabs->at(lx, ly);
                    const uint8_t src[4] = {single.r, single.g, single.b, single.a};
                    if (s_.mode == BlendMode::Normal || s_.mode == BlendMode::Behind) {
                        // Alpha gardé : la couleur que prendrait un pixel opaque (PhotoCraft #5783)
                        const float keep = 1 - k * single.a / 255.0f, laid = preserve_ ? k * work[3] / 255.0f : k;
                        for (int n = 0; n < (preserve_ ? 3 : 4); ++n) work[n] = static_cast<uint8_t>(std::clamp(work[n] * keep + src[n] * laid + 0.5f, 0.0f, 255.0f));
                    } else {
                        (preserve_ ? blendRowKeep : blendRow)(work, src, 1, static_cast<uint8_t>(k * 255 + 0.5f), s_.mode, x + ox, y + oy);
                    }
                    const uint8_t* bp = paint.under(lx, ly);
                    const float w = switched(opacity * static_cast<float>(sel) / 255.0f);
                    uint8_t* px = paint.pixel(*this, lx, ly);
                    for (int n = 0; n < 4; ++n) px[n] = static_cast<uint8_t>(static_cast<float>(bp[n]) + (static_cast<float>(work[n]) - static_cast<float>(bp[n])) * w + 0.5f);
                    continue;
                }

                if (!cov) cov = &paint.own(cov_).own();
                const int lx = x - tx * kTile, ly = y - ty * kTile;
                uint16_t& c = (*cov)[static_cast<size_t>(ly) * kTile + lx];
                const float top = 65535.0f * ceiling;
                uint16_t* depth = nullptr;
                bool deeper = false;
                if (wet) {
                    // Profondeur de ce tampon en ce pixel ; le trait garde la plus grande
                    if (!deep) deep = &paint.own(depth_).own();
                    depth = &(*deep)[static_cast<size_t>(ly) * kTile + lx];
                    const auto dd16 = static_cast<uint16_t>(std::clamp(sampled ? raw : 1 - round.depth(x + ox, y + oy), 0.0f, 1.0f) * 65535 + 0.5f);
                    if (dd16 > *depth) {
                        *depth = dd16;
                        deeper = true;
                    }
                }
                if (mixing) {
                    // Une couleur se pose par-dessus les précédentes, même où la couverture est à son plafond
                    const size_t channels = exact ? 9 : 4;
                    if (!mix) mix = &paint.own(mix_).own();
                    if (mix->empty()) mix->resize(static_cast<size_t>(kTile) * kTile * channels);
                    mixColor(&(*mix)[(static_cast<size_t>(ly) * kTile + static_cast<size_t>(lx)) * channels], dd.color, static_cast<float>(c) / 65535.0f, a * flow, ceiling);
                    deeper = c > 0;
                }
                if (c >= top && !deeper) continue;
                const auto nc = c >= top ? c : fine ? std::max(c, static_cast<uint16_t>(top * a + 0.5f)) : static_cast<uint16_t>(c + (top - c) * a * flow + 0.5f);
                if (nc == c && !deeper) continue;
                c = nc;

                covered = true;
                if (dual) continue; // composé après les tampons de la seconde pointe
                const size_t i = static_cast<size_t>(ly) * kTile + static_cast<size_t>(lx);
                uint16_t most = c, deepest = depth ? *depth : uint16_t(0);
                const TilePaint::Other* other = paint.others.empty() ? nullptr : paint.strongest(i, most, deepest);
                const std::vector<float>* colors = other ? other->mix : mix;
                float k = static_cast<float>(most) / 65535.0f;
                if (depth) k = wetCoverage(k, 1 - static_cast<float>(deepest) / 65535.0f, wetMeasured_);
                compose(paint, x, y, k, sel, dd.color, colors ? &(*colors)[i * (exact ? 9 : 4)] : nullptr);
            }
        }
        if (dual && covered) {
            Rect& r = paint.own(dualDirty_);
            r = r.united(part);
        }
    };
    // Chaque tuile ne dépend que d'elle-même : un grand tampon se peint sur plusieurs cœurs, avec le même résultat qu'à la suite
    const int tx0 = floorDiv(local.x, kTile), ty0 = floorDiv(local.y, kTile), columns = floorDiv(local.right() - 1, kTile) - tx0 + 1;
    const auto count = static_cast<size_t>(columns) * static_cast<size_t>(floorDiv(local.bottom() - 1, kTile) - ty0 + 1);
    const auto tile = [&](size_t i, std::mutex* creation) { paintTile(tx0 + static_cast<int>(i) % columns, ty0 + static_cast<int>(i) / columns, creation); };
    if (static_cast<int64_t>(box.w) * box.h >= kParallelDab && (!source_ || source_.concurrent())) {
        std::mutex creation;
        parallelFor(count, [&](size_t i) { tile(i, &creation); });
    } else {
        for (size_t i = 0; i < count; ++i) tile(i, nullptr);
    }
    return box;
}

BrushSettings clearBrushControls(const BrushSettings& current)
{
    BrushSettings b = current;
    const BrushSettings d;
    const auto free = [&](BrushSection s) { return !current.locked(s); };
    if (free(BrushSection::Shape)) b.shapeDynamics = d.shapeDynamics;
    if (free(BrushSection::Scattering)) b.scattering = d.scattering;
    if (free(BrushSection::Texture)) b.texture = d.texture;
    if (free(BrushSection::Dual)) b.dualBrush = d.dualBrush;
    if (free(BrushSection::Color)) b.colorDynamics = d.colorDynamics;
    if (free(BrushSection::Transfer)) b.transfer = d.transfer;
    if (free(BrushSection::Pose)) b.pose = d.pose;
    if (free(BrushSection::Noise)) b.noise = d.noise;
    if (free(BrushSection::WetEdges)) b.wetEdges = d.wetEdges;
    if (free(BrushSection::BuildUp)) {
        b.buildUp = d.buildUp;
        b.buildUpRate = d.buildUpRate;
    }
    if (free(BrushSection::ProtectTexture)) b.protectTexture = d.protectTexture;
    return b;
}

BrushSettings resetLockedSections(const BrushSettings& current, const BrushSettings* preset)
{
    BrushSettings b = current;
    b.locks = 0;
    if (!preset) return b;
    BrushSettings p = *preset;
    p.resizeWithDual(current.size); // la Forme double garde sa proportion, comme au choix de la forme prédéfinie
    if (current.locked(BrushSection::Shape)) b.shapeDynamics = p.shapeDynamics;
    if (current.locked(BrushSection::Scattering)) b.scattering = p.scattering;
    if (current.locked(BrushSection::Texture)) b.texture = p.texture;
    if (current.locked(BrushSection::Dual)) b.dualBrush = p.dualBrush;
    if (current.locked(BrushSection::Color)) b.colorDynamics = p.colorDynamics;
    if (current.locked(BrushSection::Transfer)) b.transfer = p.transfer;
    if (current.locked(BrushSection::Pose)) b.pose = p.pose;
    if (current.locked(BrushSection::Noise)) b.noise = p.noise;
    if (current.locked(BrushSection::WetEdges)) b.wetEdges = p.wetEdges;
    if (current.locked(BrushSection::BuildUp)) {
        b.buildUp = p.buildUp;
        b.buildUpRate = p.buildUpRate;
    }
    if (current.locked(BrushSection::ProtectTexture)) b.protectTexture = p.protectTexture;
    return b;
}

} // namespace img

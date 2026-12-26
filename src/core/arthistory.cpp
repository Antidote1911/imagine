#include "arthistory.h"

#include "blendnative.h"
#include "paintnative.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace img {

namespace {

struct StyleParams {
    float spacing, scatter, curlDeg, size; // points posés le long du chemin
    float length;                          // longueur d'un trait avec une pointe de 10 px
    float wiggle;                          // plus grand écart d'un pas à sa route, en radians
    float turn;                            // rotation d'une boucle sur toute sa longueur, en radians
};

constexpr float kPi = std::numbers::pi_v<float>;

// Valeurs de PhotoCraft
StyleParams params(ArtStyle s)
{
    switch (s) {
    case ArtStyle::TightShort: return {0.35f, 0.00f, 0, 0.7f, 22, 0.35f, 0};
    case ArtStyle::TightMedium: return {0.55f, 0.00f, 0, 0.9f, 47, 0.25f, 0};
    case ArtStyle::TightLong: return {0.85f, 0.05f, 0, 1.1f, 97, 0.45f, 0};
    case ArtStyle::LooseMedium: return {0.70f, 0.45f, 0, 1.0f, 51, 0.06f, 0};
    case ArtStyle::LooseLong: return {1.10f, 0.70f, 0, 1.2f, 108, 0.06f, 0};
    case ArtStyle::Dab: return {1.60f, 0.10f, 0, 1.0f, 0, 0, 0};
    case ArtStyle::TightCurl: return {0.50f, 0.05f, 18, 0.9f, 87, 0.05f, kPi};
    case ArtStyle::LooseCurl: return {0.80f, 0.40f, 28, 1.1f, 87, 0.05f, kPi / 3};
    // PhotoCraft n’a pas de valeurs pour ces deux styles. Garder la dispersion et la rotation des boucles, avec la taille
    // des touches longues, un pas étiré d’environ 1,56 et la longueur dans le rapport du style long au style moyen.
    case ArtStyle::TightCurlLong: return {0.80f, 0.05f, 18, 1.1f, 180, 0.05f, kPi};
    case ArtStyle::LooseCurlLong: return {1.25f, 0.40f, 28, 1.2f, 184, 0.05f, kPi / 3};
    default: return params(ArtStyle::TightMedium);
    }
}

constexpr uint32_t kMaxDabs = 4096;                  // points posés le long d'un chemin
constexpr uint32_t kMaxBurst = 150;                  // traits d'une rafale
constexpr uint32_t kMaxStrokeDabs = kMaxDabs * 64 / kMaxBurst; // touches d'un trait
constexpr float kFullBurstRatio = 5;                 // Zone / pointe à partir duquel la rafale est entière
constexpr float kLengthJitter = 0.08f;               // la longueur varie d'autant d'un trait à l'autre
constexpr float kMeasuredTip = 40.0f;                // plus grande pointe mesurée
constexpr float kStartRadius = 2.5f;
constexpr float kToleranceScale = 0.6f;

uint32_t mix32(uint32_t seed, uint32_t dab, uint32_t lane)
{
    uint32_t x = seed ^ (dab * 0x9E3779B9u) ^ (lane * 0x85EBCA6Bu);
    x += 0x9E3779B9u;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

float signed01(uint32_t seed, uint32_t dab, uint32_t lane) { return static_cast<float>(mix32(seed, dab, lane) >> 8) * (2.0f / 16777215.0f) - 1.0f; }

float unitPressure(float p) { return std::isfinite(p) ? std::clamp(p, 0.0f, 1.0f) : 1.0f; }

// La route le long de la ligne de niveau de la luminosité en (x, y), rien si la source y est unie. Le gradient se lit sur
// une grille de 7 × 7 points à moins de reach, par paires opposées : un côté absent ne le fait pas pencher.
std::optional<std::array<float, 2>> levelDirection(const ArtLight& light, float x, float y, float reach)
{
    const float step = reach / 3;
    double gx = 0, gy = 0, norm = 0;
    for (int j = 0; j <= 3; ++j)
        for (int i = j == 0 ? 1 : -3; i <= 3; ++i) {
            const float ox = static_cast<float>(i) * step, oy = static_cast<float>(j) * step;
            const std::optional<float> a = light(x + ox, y + oy);
            const std::optional<float> b = a ? light(x - ox, y - oy) : std::nullopt;
            if (!b) continue;
            const double d = *a - *b;
            gx += d * ox;
            gy += d * oy;
            norm += 2.0 * (ox * ox + oy * oy);
        }
    if (norm <= 0) return std::nullopt;
    gx /= norm;
    gy /= norm;
    const double g = std::hypot(gx, gy);
    if (!std::isfinite(g) || g < 1e-6) return std::nullopt; // moins d'un centième de niveau sur 40 px
    return std::array{static_cast<float>(-gy / g), static_cast<float>(gx / g)};
}

// d ou son opposé, celui qui va dans le sens de along
std::array<float, 2> orient(std::array<float, 2> d, std::array<float, 2> along)
{
    if (d[0] * along[0] + d[1] * along[1] < 0) return {-d[0], -d[1]};
    return d;
}

Rect dabRect(const ArtDab& d, float reach = 1)
{
    const float r = d.radius * reach + 1;
    const int x0 = static_cast<int>(std::floor(d.x - r)), y0 = static_cast<int>(std::floor(d.y - r));
    return {x0, y0, static_cast<int>(std::ceil(d.x + r)) - x0, static_cast<int>(std::ceil(d.y + r)) - y0};
}

// Ajoute la couverture k d'une touche à celle du trait : des touches qui se recouvrent restent à l'opacité de la forme
void build(float& c, float k) { c += (1 - c) * k; }

// Couverture de la touche ronde sur les n pixels de la ligne y à partir de x
void coverRow(const ArtDab& d, int x, int y, int n, float hardness, float* out)
{
    const float r = d.radius, inner = r * std::clamp(hardness, 0.0f, 1.0f), dy = static_cast<float>(y) + 0.5f - d.y, dy2 = dy * dy;
    const bool soft = r - inner >= 1e-3f;
    // Au cœur de la touche la couverture est entière, sans calcul de distance
    const float full = std::min(inner, r - 0.5f), full2 = full > 0 ? full * full : -1;
    const float outer2 = (r + 0.5f) * (r + 0.5f);
    for (int i = 0; i < n; ++i) {
        const float dx = static_cast<float>(x + i) + 0.5f - d.x, d2 = dx * dx + dy2;
        if (d2 <= full2) {
            out[i] = 1;
            continue;
        }
        if (d2 >= outer2) continue;
        const float dist = std::sqrt(d2);
        float k = std::clamp(r + 0.5f - dist, 0.0f, 1.0f);
        if (soft && dist > inner) {
            const float t = std::min((dist - inner) / (r - inner), 1.0f);
            k *= 1 - t * t * (3 - 2 * t);
        }
        build(out[i], k);
    }
}

// La même pour une pointe calculée aplatie : le même profil du centre au bord, et un bord d'un pixel tout autour
void coverFlatRow(const ArtDab& d, int x, int y, int n, float hardness, float roundness, float sn, float cs, float* out)
{
    const float r = d.radius, dy = static_cast<float>(y) + 0.5f - d.y, shorter = std::min(std::max(r * roundness, 0.5f), r);
    const float inner = std::clamp(hardness, 0.0f, 1.0f);
    for (int i = 0; i < n; ++i) {
        const float dx = static_cast<float>(x + i) + 0.5f - d.x;
        if (dx * dx + dy * dy >= (r + 0.5f) * (r + 0.5f)) continue;
        const float u = (dx * cs - dy * sn) / r, v = (dx * sn + dy * cs) / shorter; // le long et en travers du grand axe
        const float q = std::sqrt(u * u + v * v);                                    // 0 au centre, 1 au bord
        if (q <= 0) {
            out[i] = 1;
            continue;
        }
        const float slope = std::sqrt(u * u / (r * r) + v * v / (shorter * shorter)) / q; // de combien q croît par pixel
        float k = std::clamp(0.5f - (q - 1) / slope, 0.0f, 1.0f);
        if (q > inner && (1 - inner) * r >= 1e-3f) {
            const float t = std::min((q - inner) / (1 - inner), 1.0f);
            k *= 1 - t * t * (3 - 2 * t);
        }
        build(out[i], k);
    }
}

// Les quatre modes de couleur de la Forme d'historique artistique travaillent directement sur les
// couches Lab ou CMJN (#18330). Un fond transparent laisse la couleur de la source intacte.
void blendArtSample(BlendMode mode, ColorMode space, const float* base, float* sample)
{
    if (mode != BlendMode::Hue && mode != BlendMode::Saturation && mode != BlendMode::Color && mode != BlendMode::Luminosity) return;
    if (space != ColorMode::Lab && space != ColorMode::Cmyk) return;
    const bool lab = space == ColorMode::Lab;
    const float alpha = std::clamp(base[lab ? 3 : 4], 0.0f, 1.0f);
    if (alpha <= 0) return;
    if (lab) {
        // La teinte fixe la direction dans le plan a*b*, la saturation sa plus grande composante.
        const auto strength = [](const float* p) {
            return std::max(std::abs(p[1] * 255 - 128), std::abs(p[2] * 255 - 128));
        };
        const bool sourceDirection = mode == BlendMode::Hue || mode == BlendMode::Color;
        const float* direction = sourceDirection ? sample : base;
        const float from = strength(direction);
        const float to = strength(mode == BlendMode::Saturation || mode == BlendMode::Color ? sample : base);
        const float scale = from > 0 ? to / from : 0;
        if (mode != BlendMode::Luminosity) sample[0] = std::lerp(sample[0], base[0], alpha);
        for (int i : {1, 2}) {
            const float blended = ((direction[i] * 255 - 128) * scale + 128) / 255;
            sample[i] = std::lerp(sample[i], blended, alpha);
        }
    } else {
        // Le noir vient du fond, sauf pour Luminosité. Les trois encres s'inversent avant et après le calcul RVB.
        const auto inverse = [](const float* p) { return std::array<float, 3>{1 - p[0], 1 - p[1], 1 - p[2]}; };
        const auto color = blendExact(mode, inverse(base), inverse(sample), {});
        for (size_t i = 0; i < 3; ++i) sample[i] = std::lerp(sample[i], 1 - color[i], alpha);
        if (mode != BlendMode::Luminosity) sample[3] = std::lerp(sample[3], base[3], alpha);
    }
}

} // namespace

float artStrokeLength(float size, ArtStyle style)
{
    // Doubler la pointe allonge le trait de moins du double, et moins encore au-delà de la plus grande pointe mesurée
    return params(style).length * std::pow(std::min(size, kMeasuredTip) / 10, 0.75f) * std::pow(std::max(size / kMeasuredTip, 1.0f), 0.6f);
}

int artBurstCount(float size, float area, ArtStyle style)
{
    if (!(size > 0) || !(area > 0)) return 1;
    // À partir de cinq pointes, tous les styles font partir autant de traits ; en dessous leur nombre tombe vite, plus encore
    // pour les boucles (#31200). Tamponner avec une grande pointe n'est pas mesuré et reste proportionnel.
    const float ratio = area / size, short_ = std::min(ratio / kFullBurstRatio, 1.0f);
    const float fall = style == ArtStyle::Dab ? 1 : params(style).turn != 0 ? short_ * short_ * short_ * short_ : short_ * short_;
    return static_cast<int>(std::clamp(std::round(7 * ratio * fall), 1.0f, static_cast<float>(kMaxBurst)));
}

float artSpacing(float size, float area, ArtStyle style) { return size * params(style).spacing * (0.25f + 0.02f * area); }

// ---------------------------------------------------------------- appui maintenu

namespace {
constexpr double kHoldMs = 16, kFastMs = 1.6, kClickMs = 200;
constexpr int kHoldMax = 250, kFastMax = 2500, kMaxPathDabs = 4096;
double pathStep(ArtPoint a, ArtPoint b) { return std::hypot(double(a.x) - b.x, double(a.y) - b.y); }
} // namespace

ArtHold::ArtHold(ArtPoint press, double ms, float area, float spacing)
    : press_(press), at_(press), end_(press), radius_(std::max(area, 0.0f) / 2.0), spacing_(std::max(double(spacing), 0.01)), since_(ms) {}

bool ArtHold::take(ArtPoint p)
{
    // Le premier départ allonge aussi le retour au point tenu, de la Zone au plus
    const double cost = (pathStep(end_, p) + (startsHere_ == 0 ? radius_ : 0)) / spacing_;
    if (full_ || kMaxPathDabs - points_ <= 1 || dabs_ + cost > kMaxPathDabs) return !(full_ = true);
    dabs_ += cost;
    ++points_;
    return true;
}

void ArtHold::advance(ArtPoint p, double ms, std::vector<ArtPoint>& out)
{
    const auto near = [](ArtPoint a, ArtPoint b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y) <= 0.25f; };
    if (!near(p, at_)) {
        // Le geste repart du point tenu : le chemin ne coupe pas depuis le dernier départ
        if (startsHere_ > 0) out.push_back(at_);
        dabs_ += pathStep(at_, p) / spacing_;
        ++points_;
        out.push_back(end_ = at_ = p);
        since_ = ms;
        startsHere_ = 0;
    }
    if (!movedAt_ && !near(p, press_)) movedAt_ = ms;
    if (radius_ <= 0) return;
    int due;
    if (movedAt_) due = static_cast<int>(std::min((ms - *movedAt_) / kFastMs, double(kFastMax))) - fast_;
    else due = ms - since_ < kClickMs ? 0 : static_cast<int>(std::min((ms - since_) / kHoldMs, double(kHoldMax))) - startsHere_;
    for (; due > 0; --due) {
        const double k = starts_ + 1, a = std::fmod(k * 0.754877666246693, 1.0) * 2 * 3.14159265358979323846, d = radius_ * std::sqrt(std::fmod(k * 0.569840290998053, 1.0));
        const ArtPoint q{static_cast<float>(at_.x + d * std::cos(a)), static_cast<float>(at_.y + d * std::sin(a)), at_.pressure};
        if (!take(q)) return;
        ++starts_;
        ++startsHere_;
        if (movedAt_) ++fast_;
        out.push_back(end_ = q);
    }
}

// ---------------------------------------------------------------- points le long du chemin

ArtWalker::ArtWalker(const ArtHistorySettings& s) : size_(s.size), seed_(s.seed)
{
    const StyleParams p = params(s.style);
    scatter_ = p.scatter;
    curl_ = p.curlDeg * kPi / 180;
    spacing_ = std::max(artSpacing(s.size, s.area, s.style), 0.25f);
    radius_ = std::max(s.size * p.size * 0.5f, 0.5f);
}

ArtDab ArtWalker::pose(float x, float y, float tx, float ty, float pressure)
{
    const uint32_t i = index_++;
    ArtDab d;
    d.x = x + scatter_ * size_ * signed01(seed_, i, 1);
    d.y = y + scatter_ * size_ * signed01(seed_, i, 2);
    d.theta = std::atan2(ty, tx) + static_cast<float>(i) * curl_ + scatter_ * signed01(seed_, i, 3);
    d.radius = radius_;
    d.pressure = unitPressure(pressure);
    return d;
}

ArtDab ArtWalker::begin(ArtPoint p)
{
    last_ = p;
    carry_ = 0;
    index_ = 0;
    return pose(p.x, p.y, 1, 0, p.pressure);
}

void ArtWalker::add(ArtPoint p, std::vector<ArtDab>& out)
{
    const float dx = p.x - last_.x, dy = p.y - last_.y, len = std::hypot(dx, dy);
    if (!(len >= 1e-6f)) return;
    float consumed = 0;
    while (carry_ + (len - consumed) >= spacing_) {
        consumed += spacing_ - carry_;
        if (consumed > len || index_ >= kMaxDabs) break;
        const float t = consumed / len;
        out.push_back(pose(last_.x + dx * t, last_.y + dy * t, dx, dy, p.pressure)); // la pression de l'évènement vaut pour tous ses points
        carry_ = 0;
    }
    carry_ += len - consumed;
    last_ = p;
}

std::vector<ArtDab> placeArtDabs(const std::vector<PointF>& points, const ArtHistorySettings& s)
{
    std::vector<ArtDab> out;
    if (points.empty()) return out;
    ArtWalker walk(s);
    out.push_back(walk.begin({points[0].x, points[0].y}));
    for (size_t i = 1; i < points.size(); ++i) walk.add({points[i].x, points[i].y}, out);
    return out;
}

// ---------------------------------------------------------------- générateur de traits

ArtGenerator::ArtGenerator(const ArtHistorySettings& s, ArtLight light)
    : s_(s), light_(std::move(light)), walk_(s), turnSign_(signed01(s.seed, 0, 8) < 0 ? -1.0f : 1.0f)
{
}

float ArtGenerator::dabStep() const
{
    // Un pixel au moins, et assez pour que le plus long trait garde un nombre raisonnable de touches
    const float longest = artStrokeLength(s_.size, s_.style) * (1 + kLengthJitter);
    return std::max({s_.spacing * s_.across * s_.size, 1.0f, longest / static_cast<float>(kMaxStrokeDabs - 2)});
}

void ArtGenerator::trace(uint32_t idx, float x, float y, std::array<float, 2> heading, std::array<float, 2> fallback, float pressure, ArtStrokes& out)
{
    // Avec la pression sur la taille, le trait d'un appui léger est le trait entier réduit : ses touches, leur écart, sa
    // longueur et l'étalement de sa couleur (#21963). C'est la longueur de la pointe entière qui est réduite : celle d'une
    // pointe plus petite diminue moins vite que la pointe.
    const StyleParams style = params(s_.style);
    pressure = unitPressure(pressure);
    const float scale = s_.pressureSize ? pressure : 1.0f, tip = s_.size * scale;
    const float reach = std::max(0.5f * s_.size, 4.0f);
    const float len = artStrokeLength(s_.size, s_.style) * scale * (1 + kLengthJitter * signed01(s_.seed, idx, 9));
    // La route tourne tous les 70 % de la pointe entière ; les touches s'y posent au pas de la pointe
    const float step = std::max(0.7f * s_.size, 1.0f) * scale, every = dabStep() * scale;
    ArtStroke stroke{x, y, out.dabs.size(), 0, 0.15f * tip + 0.8f};
    ArtDab d{x, y, 0, tip * 0.5f, s_.pressureOpacity && s_.hardness == 1 ? pressure : 1.0f};
    if (d.radius <= 0 || d.pressure <= 0) return; // un évènement sans pression ne peint rien
    const auto start = levelDirection(light_, x, y, reach);
    std::array<float, 2> dir = start ? orient(*start, heading) : fallback;
    float angle = std::atan2(dir[1], dir[0]);
    d.theta = angle;
    out.dabs.push_back(d);
    float walked = 0, last = 0; // chemin parcouru, et où en est la dernière touche
    for (uint32_t k = 1; walked + 1e-3f < len; ++k) {
        const float dist = std::min(step, len - walked);
        float theta;
        if (style.turn != 0) {
            // Une boucle part le long de la ligne de niveau, puis tourne toujours du même côté
            theta = angle += turnSign_ * style.turn * dist / len;
        } else {
            if (const auto level = levelDirection(light_, x, y, reach)) {
                dir = orient(*level, dir);
                angle = std::atan2(dir[1], dir[0]);
            }
            theta = angle + style.wiggle * signed01(s_.seed, idx, 10 + k);
        }
        const float cs = std::cos(theta), sn = std::sin(theta);
        d.theta = theta;
        while (last + every <= walked + dist) {
            last += every;
            d.x = x + (last - walked) * cs;
            d.y = y + (last - walked) * sn;
            out.dabs.push_back(d);
        }
        x += dist * cs;
        y += dist * sn;
        walked += dist;
    }
    // Des touches qui se touchent font une ligne, qui court sur toute la longueur ; séparées, elles gardent leur écart
    if (every <= std::max(tip * s_.across, scale) && len - last > 1e-3f * len) {
        d.x = x;
        d.y = y;
        out.dabs.push_back(d);
    }
    stroke.len = out.dabs.size() - stroke.first;
    if (stroke.len > 0) out.strokes.push_back(stroke);
}

void ArtGenerator::begin(ArtPoint p, ArtStrokes& out)
{
    walk_.begin(p);
    // Le sens commun de la rafale le long des lignes de niveau
    const float headingAngle = kPi * signed01(s_.seed, 0, 7);
    const std::array<float, 2> heading{std::cos(headingAngle), std::sin(headingAngle)};
    const int n = artBurstCount(s_.size, s_.area, s_.style);
    const float r = std::max(s_.area, 0.0f) / 2;
    constexpr float golden = 2.3999632f;
    for (int i = 0; i < n; ++i) {
        const auto idx = static_cast<uint32_t>(i);
        // Répartis dans le cercle, le premier au point de l'appui
        const float d = r * std::sqrt(static_cast<float>(i) / static_cast<float>(n));
        const float a = static_cast<float>(i) * golden + headingAngle + 0.3f * signed01(s_.seed, idx, 5);
        const float w = kPi * signed01(s_.seed, idx, 6); // sur une source unie, chacun prend sa propre route
        trace(idx, p.x + d * std::cos(a), p.y + d * std::sin(a), heading, {std::cos(w), std::sin(w)}, p.pressure, out);
    }
}

void ArtGenerator::add(ArtPoint p, ArtStrokes& out)
{
    std::vector<ArtDab> anchors;
    walk_.add(p, anchors);
    for (const ArtDab& a : anchors) {
        const std::array<float, 2> tangent{std::cos(a.theta), std::sin(a.theta)};
        trace(kMaxBurst + anchors_++, a.x, a.y, tangent, tangent, a.pressure, out);
    }
}

// ---------------------------------------------------------------- peinture

ArtHistoryStroke::ArtHistoryStroke(Plane& target, Plane source, ArtHistorySettings s, Rect bounds, const Mask& selection, bool lockTransparency)
    : target_(target), source_(std::move(source)), s_(s), bounds_(bounds), selection_(selection), lock_(lockTransparency), color_(target.pixels.color()),
      alpha_(color_ ? static_cast<size_t>(color_->format.channels()) - 1 : 3), read_(PixelSource::of(source_)),
      generator_(s, [this](float x, float y) { return lightAt(x, y); })
{
}

Rect ArtHistoryStroke::begin(float x, float y, float pressure)
{
    started_ = true;
    ArtStrokes g;
    generator_.begin({x, y, pressure}, g);
    return paint(g);
}

Rect ArtHistoryStroke::add(float x, float y, float pressure)
{
    if (!started_) return begin(x, y, pressure);
    ArtStrokes g;
    generator_.add({x, y, pressure}, g);
    return paint(g);
}

bool ArtHistoryStroke::sourceAt(int x, int y, Pixel& px) const
{
    if (!bounds_.contains(x, y)) return false;
    if (color_) {
        read_.read(*color_, x, y, px.data());
        return true;
    }
    const Rgba8 p = source_.pixelAt(x, y);
    const float a = p.a ? static_cast<float>(p.a) : 1.0f;
    px = {static_cast<float>(p.r) / a, static_cast<float>(p.g) / a, static_cast<float>(p.b) / a, static_cast<float>(p.a) / 255.0f};
    return true;
}

std::optional<float> ArtHistoryStroke::lightAt(float x, float y) const
{
    Pixel px;
    const float fx = std::floor(x), fy = std::floor(y);
    if (!(fx >= static_cast<float>(bounds_.x) && fy >= static_cast<float>(bounds_.y) && fx < static_cast<float>(bounds_.right()) &&
          fy < static_cast<float>(bounds_.bottom())) ||
        !sourceAt(static_cast<int>(fx), static_cast<int>(fy), px))
        return std::nullopt;
    const std::array<float, 4> c = color_ ? pixelToRgba(color_->format, px.data(), color_->cmyk.get()) : std::array{px[0], px[1], px[2], px[3]};
    return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
}

// Le blanc du mode dans les couches natives, rien pour un mode que la règle du blanc ne connaît pas
static std::optional<std::array<float, 5>> whiteOf(ColorMode mode)
{
    switch (mode) {
    case ColorMode::Rgb: return std::array<float, 5>{1, 1, 1};
    case ColorMode::Grayscale: return std::array<float, 5>{1};
    case ColorMode::Cmyk: return std::array<float, 5>{};
    case ColorMode::Lab: return std::array<float, 5>{1, 128 / 255.0f, 128 / 255.0f};
    default: return std::nullopt;
    }
}

// La différence moyenne entre la source et le calque autour du départ du trait
bool ArtHistoryStroke::heldBack(const ArtDab& d) const
{
    if (s_.tolerance <= 0) return false;
    double sum = 0, fromWhite = 0;
    int count = 0;
    bool colourCounts = false;
    // Un trait part aussi d'un endroit assez proche du blanc, si tous les pixels comparés sont opaques (#28459)
    const std::optional<Pixel> white = s_.white ? whiteOf(color_ ? color_->format.mode : ColorMode::Rgb) : std::nullopt;
    bool nearWhite = white.has_value();
    // Un pixel translucide se compare tel qu'il paraît sur du blanc (#28460), sauf si la transparence est verrouillée
    const bool over = white && !lock_;
    const auto flatten = [&](Pixel& p) {
        for (size_t c = 0; c < alpha_; ++c) p[c] = p[c] * p[alpha_] + (*white)[c] * (1 - p[alpha_]);
        p[alpha_] = 1;
    };
    const size_t colours = s_.gray ? 1 : alpha_;
    for (int y = static_cast<int>(std::floor(d.y - kStartRadius)); y <= static_cast<int>(std::floor(d.y + kStartRadius)); ++y)
        for (int x = static_cast<int>(std::floor(d.x - kStartRadius)); x <= static_cast<int>(std::floor(d.x + kStartRadius)); ++x) {
            if (std::hypot(static_cast<float>(x) + 0.5f - d.x, static_cast<float>(y) + 0.5f - d.y) > kStartRadius) continue;
            Pixel s, t;
            if (!sourceAt(x, y, s)) continue;
            if (s[alpha_] <= 0) {
                nearWhite = false;
                continue;
            }
            if (color_) readNative(target_.pixels, *color_, {x - target_.x, y - target_.y, 1, 1}, t.data());
            else {
                const Rgba8 p = target_.pixelAt(x, y);
                const float a = p.a ? static_cast<float>(p.a) : 1.0f;
                t = {static_cast<float>(p.r) / a, static_cast<float>(p.g) / a, static_cast<float>(p.b) / a, static_cast<float>(p.a) / 255.0f};
            }
            if (over) flatten(s), flatten(t);
            nearWhite = nearWhite && std::min(s[alpha_], t[alpha_]) >= 1 - 1e-6f;
            if (nearWhite) {
                float away = 0;
                for (size_t c = 0; c < alpha_; ++c) away += (t[c] - (*white)[c]) * (t[c] - (*white)[c]);
                fromWhite += std::sqrt(away);
            }
            float colour = 0;
            for (size_t c = 0; c < colours; ++c) colour += (s[c] - t[c]) * (s[c] - t[c]);
            colour = std::sqrt(colour) * kToleranceScale;
            const float alpha = std::abs(s[alpha_] - t[alpha_]);
            colourCounts |= colour > alpha;
            sum += std::max(colour, alpha);
            ++count;
        }
    if (count == 0) return true; // rien à comparer (hors de la source) : le trait n'y change rien
    if (nearWhite && static_cast<float>(fromWhite / count) < s_.tolerance) return false;
    const float mean = static_cast<float>(sum / count), threshold = s_.tolerance * kToleranceScale;
    return mean < threshold || (colourCounts && mean == threshold);
}

// La couleur de la source autour du départ, moyenne gaussienne pondérée par la couverture ; un grand noyau lit une grille
// d'environ 25 × 25 pixels au plus. Seuls les pixels de la zone de travail comptent.
std::optional<ArtHistoryStroke::Pixel> ArtHistoryStroke::colourOf(const ArtStroke& s) const
{
    const float reach = 3 * s.sigma;
    const int stride = std::max(static_cast<int>(std::ceil(reach / 12)), 1);
    std::array<double, 5> sum{};
    double weight = 0;
    for (int y = static_cast<int>(std::floor(s.y - reach)); y <= static_cast<int>(std::floor(s.y + reach)); y += stride)
        for (int x = static_cast<int>(std::floor(s.x - reach)); x <= static_cast<int>(std::floor(s.x + reach)); x += stride) {
            Pixel px;
            if (!sourceAt(x, y, px)) continue;
            const float dx = static_cast<float>(x) + 0.5f - s.x, dy = static_cast<float>(y) + 0.5f - s.y;
            const double w = std::exp(-(dx * dx + dy * dy) / (2 * s.sigma * s.sigma));
            for (size_t c = 0; c < alpha_; ++c) sum[c] += w * px[c] * px[alpha_];
            sum[alpha_] += w * px[alpha_];
            weight += w;
        }
    if (weight <= 0 || sum[alpha_] <= 0) return std::nullopt; // une source transparente laisse le calque tel quel
    Pixel out{};
    out[alpha_] = static_cast<float>(sum[alpha_] / weight);
    for (size_t c = 0; c < alpha_; ++c) out[c] = static_cast<float>(color_ ? sum[c] / sum[alpha_] : sum[c] / weight); // 8 bits : prémultipliée
    return out;
}

Rect ArtHistoryStroke::paint(const ArtStrokes& g)
{
    Rect changed{};
    std::vector<Painted> batch;
    batch.reserve(g.strokes.size());
    for (const ArtStroke& s : g.strokes) {
        const std::span<const ArtDab> dabs(g.dabs.data() + s.first, s.len);
        Rect box{};
        for (const ArtDab& d : dabs) box = box.united(dabBox(d));
        box = box.intersected(bounds_);
        if (box.empty() || heldBack(dabs.front())) continue;
        const std::optional<Pixel> colour = colourOf(s);
        if (!colour) continue;
        batch.push_back({dabs, *colour, box});
        // La Tolérance regarde ce que les traits précédents ont laissé : ils se posent alors un par un
        if (s_.tolerance > 0) {
            changed = changed.united(paint(std::span<const Painted>(batch)));
            batch.clear();
        }
    }
    changed = changed.united(paint(std::span<const Painted>(batch)));
    dirty_ = dirty_.united(changed);
    return changed;
}

// Les pixels qu'une touche peut couvrir : les coins d'une pointe échantillonnée dépassent le rayon
Rect ArtHistoryStroke::dabBox(const ArtDab& d) const { return dabRect(d, s_.tip ? std::numbers::sqrt2_v<float> : 1.0f); }

void ArtHistoryStroke::coverDab(const ArtDab& d, Rect box, float* cover) const
{
    const Rect r = dabBox(d).intersected(box);
    if (r.empty()) return;
    const auto row = [&](int y) { return cover + static_cast<size_t>(y - box.y) * static_cast<size_t>(box.w) + (r.x - box.x); };
    const float radians = s_.angle * kPi / 180;
    if (s_.tip) {
        const SampledTip tip(*s_.tip, d.x, d.y, d.radius, s_.roundness, TipFrame(radians, s_.flipX, s_.flipY, {}), false);
        for (int y = r.y; y < r.bottom(); ++y)
            for (int i = 0; i < r.w; ++i) build(row(y)[i], tip.at(r.x + i, y));
    } else if (s_.roundness < 1) {
        const float sn = std::sin(radians), cs = std::cos(radians);
        for (int y = r.y; y < r.bottom(); ++y) coverFlatRow(d, r.x, y, r.w, s_.hardness, s_.roundness, sn, cs, row(y));
    } else {
        for (int y = r.y; y < r.bottom(); ++y) coverRow(d, r.x, y, r.w, s_.hardness, row(y));
    }
}

// La couverture d'un trait entier, posée d'un coup sur les pixels from … to - 1 de la ligne y ; p et touched commencent à from
void ArtHistoryStroke::compose(const Painted& s, float strength, int y, int from, int to, float* cover, float* p, uint8_t* touched) const
{
    while (from < to && cover[0] <= 0) ++from, ++cover, ++touched, p += alpha_ + 1;
    while (to > from && cover[to - from - 1] <= 0) --to;
    if (from >= to) return;
    const int count = to - from;
    for (int i = 0; i < count; ++i) cover[i] *= strength;
    if (!selection_.empty()) {
        std::array<uint8_t, kTile> kept;
        selection_.readRow(y, from, count, kept.data());
        for (size_t i = 0; i < static_cast<size_t>(count); ++i) cover[i] *= static_cast<float>(kept[i]) / 255.0f;
    }
    const size_t n = alpha_ + 1;
    if (!color_) {
        const std::array<float, 4> c{s.colour[0], s.colour[1], s.colour[2], s.colour[3]};
        if (!lock_ && s_.mode != BlendMode::Darken && s_.mode != BlendMode::Lighten) {
            for (int i = 0; i < count; ++i, p += 4) {
                const float k = cover[i], keep = 1 - c[3] * k;
                touched[i] |= k > 0;
                for (size_t q = 0; q < 4; ++q) p[q] = c[q] * k + p[q] * keep;
            }
            return;
        }
        for (int i = 0; i < count; ++i, p += 4) {
            const float k = cover[i], da = p[3];
            if (k <= 0 || (lock_ && da <= 0)) continue;
            std::array<float, 4> sp = c;
            const float sa = c[3] * k;
            if (s_.mode == BlendMode::Darken || s_.mode == BlendMode::Lighten)
                // Dans le recouvrement, comparer les couleurs droites. Les produits croisés
                // permettent de rester en prémultiplié, même si la destination est transparente.
                for (size_t q = 0; q < 3; ++q) {
                    const float src = c[q] * da, dst = p[q] * c[3];
                    sp[q] = c[q] * (1 - da) + (s_.mode == BlendMode::Darken ? std::min(src, dst) : std::max(src, dst));
                }
            if (lock_) {
                // La couleur se mêle en conservant l’alpha de départ.
                const float oa = sa + da * (1 - sa);
                for (size_t q = 0; q < 3; ++q) p[q] = (sp[q] * k + p[q] * (1 - sa)) / oa * da;
            } else {
                for (size_t q = 0; q < 4; ++q) p[q] = sp[q] * k + p[q] * (1 - sa);
            }
            touched[i] = 1;
        }
        return;
    }
    const size_t a = alpha_;
    for (int i = 0; i < count; ++i, p += n) {
        const float k = cover[i];
        if (k <= 0 || (lock_ && p[a] <= 0)) continue;
        Pixel sp = s.colour;
        if (s_.mode == BlendMode::Darken || s_.mode == BlendMode::Lighten) {
            // En CMJN une encre plus dense assombrit la couleur.
            const bool minimum = (s_.mode == BlendMode::Darken) != (color_->format.mode == ColorMode::Cmyk);
            for (size_t q = 0; q < a; ++q) sp[q] = std::lerp(sp[q], minimum ? std::min(p[q], sp[q]) : std::max(p[q], sp[q]), p[a]);
        } else if (s_.mode != BlendMode::Normal) blendArtSample(s_.mode, color_->format.mode, p, sp.data());
        const float sa = sp[a] * k, under = p[a] * (1 - sa), oa = sa + under;
        for (size_t q = 0; q < a; ++q) p[q] = (sp[q] * sa + p[q] * under) / oa;
        if (!lock_) p[a] = oa;
        touched[i] = 1;
    }
}

// Les traits, dans l'ordre, tuile par tuile et en nombres à virgule : les touches d'un même appel s'ajoutent sans arrondi
Rect ArtHistoryStroke::paint(std::span<const Painted> strokes)
{
    struct Part {
        int tx, ty;
        Rect r; // document
        std::vector<float> px;
        std::vector<uint8_t> touched, bytes;
        std::optional<NativeTileWriter> writer;
    };
    struct Band {
        Part* part;
        int y0, y1;
    };
    Rect all{};
    double work = 0;
    for (const Painted& s : strokes) {
        all = all.united(s.box);
        for (const ArtDab& d : s.dabs) {
            const Rect r = dabBox(d).intersected(bounds_);
            work += static_cast<double>(r.w) * r.h;
        }
    }
    if (all.empty()) return {};
    const Rect local = all.translated(-target_.x, -target_.y);
    std::vector<Part> parts;
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Rect tile = Rect{tx * kTile + target_.x, ty * kTile + target_.y, kTile, kTile}.intersected(bounds_);
            Rect r{};
            for (const Painted& s : strokes)
                if (!s.box.intersected(tile).empty())
                    for (const ArtDab& d : s.dabs) r = r.united(dabBox(d).intersected(tile));
            if (!r.empty()) parts.push_back({tx, ty, r, {}, {}, {}, {}});
        }
    const size_t n = alpha_ + 1;
    const auto each = [&](size_t count, const auto& fn) {
        if (work > 250000) parallelFor(count, fn); // les petits gestes n'y gagneraient rien
        else
            for (size_t i = 0; i < count; ++i) fn(i);
    };
    Rect changed{};
    constexpr size_t kAtOnce = 32; // tuiles gardées en mémoire à la fois
    constexpr int kBand = 32;
    for (size_t at = 0; at < parts.size(); at += kAtOnce) {
        const std::span<Part> some(parts.data() + at, std::min(kAtOnce, parts.size() - at));
        std::vector<Band> bands;
        for (Part& p : some) {
            const size_t area = static_cast<size_t>(p.r.w) * static_cast<size_t>(p.r.h);
            p.px.resize(area * n);
            p.touched.assign(area, 0);
            if (!color_) p.bytes.resize(area * 4);
            for (int y = p.r.y; y < p.r.bottom(); y += kBand) bands.push_back({&p, y, std::min(y + kBand, p.r.bottom())});
        }
        each(bands.size(), [&](size_t b) {
            Part& p = *bands[b].part;
            const auto w = static_cast<size_t>(p.r.w);
            const Rect band{p.r.x, bands[b].y0, p.r.w, bands[b].y1 - bands[b].y0};
            const size_t first = static_cast<size_t>(band.y - p.r.y) * w, area = w * static_cast<size_t>(band.h);
            float* px = &p.px[first * n];
            if (color_) readNative(target_.pixels, *color_, band.translated(-target_.x, -target_.y), px);
            else {
                target_.pixels.readRect(band.translated(-target_.x, -target_.y), &p.bytes[first * 4], p.r.w * 4);
                for (size_t i = 0; i < area * 4; ++i) px[i] = static_cast<float>(p.bytes[first * 4 + i]) / 255.0f;
            }
            std::vector<float> cover;
            for (const Painted& s : strokes) {
                const Rect box = s.box.intersected(band);
                if (box.empty()) continue;
                cover.assign(static_cast<size_t>(box.w) * static_cast<size_t>(box.h), 0.0f);
                for (const ArtDab& d : s.dabs) coverDab(d, box, cover.data());
                // Un trait a une seule pression, celle de son évènement
                const float strength = std::clamp(s_.opacity * s.dabs.front().pressure, 0.0f, 1.0f);
                for (int y = box.y; y < box.bottom(); ++y) {
                    const size_t i = static_cast<size_t>(y - p.r.y) * w + static_cast<size_t>(box.x - p.r.x);
                    compose(s, strength, y, box.x, box.right(), &cover[static_cast<size_t>(y - box.y) * static_cast<size_t>(box.w)], &p.px[i * n], &p.touched[i]);
                }
            }
            if (!color_)
                for (size_t i = 0; i < area * 4; ++i) p.bytes[first * 4 + i] = static_cast<uint8_t>(std::clamp(px[i], 0.0f, 1.0f) * 255.0f + 0.5f);
        });
        for (Part& p : some) {
            if (std::none_of(p.touched.begin(), p.touched.end(), [](uint8_t t) { return t != 0; })) continue;
            changed = changed.united(p.r);
            if (color_) p.writer.emplace(target_.pixels, *color_, p.tx, p.ty);
            else target_.pixels.writeRect(p.r.translated(-target_.x, -target_.y), p.bytes.data(), p.r.w * 4);
        }
        if (color_)
            each(bands.size(), [&](size_t b) {
                Part& p = *bands[b].part;
                if (!p.writer) return;
                size_t i = static_cast<size_t>(bands[b].y0 - p.r.y) * static_cast<size_t>(p.r.w);
                for (int y = bands[b].y0; y < bands[b].y1; ++y)
                    for (int x = p.r.x; x < p.r.right(); ++x, ++i)
                        if (p.touched[i]) p.writer->set(x - target_.x - p.tx * kTile, y - target_.y - p.ty * kTile, &p.px[i * n]);
            });
        for (Part& p : some) std::vector<float>().swap(p.px), std::vector<uint8_t>().swap(p.touched), std::vector<uint8_t>().swap(p.bytes);
    }
    return changed;
}

} // namespace img

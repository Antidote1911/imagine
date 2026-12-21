#include "arthistory.h"

#include "blendnative.h"
#include "paintnative.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace img {

namespace {

struct StyleParams {
    float spacing, scatter, curlDeg, size;
};

// Multiplicateurs de PhotoCraft (espacement, dispersion, enroulement en degrés, taille)
StyleParams params(ArtStyle s)
{
    switch (s) {
    case ArtStyle::TightShort: return {0.35f, 0.00f, 0, 0.7f};
    case ArtStyle::TightMedium: return {0.55f, 0.00f, 0, 0.9f};
    case ArtStyle::TightLong: return {0.85f, 0.05f, 0, 1.1f};
    case ArtStyle::LooseMedium: return {0.70f, 0.45f, 0, 1.0f};
    case ArtStyle::LooseLong: return {1.10f, 0.70f, 0, 1.2f};
    case ArtStyle::Dab: return {1.60f, 0.10f, 0, 1.0f};
    case ArtStyle::TightCurl: return {0.50f, 0.05f, 18, 0.9f};
    case ArtStyle::LooseCurl: return {0.80f, 0.40f, 28, 1.1f};
    // PhotoCraft n’a pas de valeurs pour ces deux styles. Garder la dispersion et la
    // rotation des boucles, avec la taille des touches longues et un pas étiré d’environ 1,56.
    case ArtStyle::TightCurlLong: return {0.80f, 0.05f, 18, 1.1f};
    case ArtStyle::LooseCurlLong: return {1.25f, 0.40f, 28, 1.2f};
    default: return {0.55f, 0.00f, 0, 0.9f};
    }
}

constexpr uint32_t kMaxDabs = 4096;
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

float coverageAt(const ArtDab& d, int x, int y, float hardness)
{
    const float dist = std::hypot(x + 0.5f - d.x, y + 0.5f - d.y);
    if (dist >= d.radius + 0.5f) return 0;
    const float edge = std::clamp(d.radius + 0.5f - dist, 0.0f, 1.0f);
    const float inner = d.radius * std::clamp(hardness, 0.0f, 1.0f);
    float falloff = 1;
    if (dist > inner && d.radius - inner >= 1e-3f) {
        const float t = std::clamp((dist - inner) / (d.radius - inner), 0.0f, 1.0f);
        falloff = 1 - t * t * (3 - 2 * t);
    }
    return edge * falloff;
}

// Lecture bilinéaire prémultipliée (centres des pixels en i + 0,5), en 0..1
void sample(const Plane& src, float sx, float sy, float out[4])
{
    const float lx = sx - 0.5f, ly = sy - 0.5f;
    const int x0 = static_cast<int>(std::floor(lx)), y0 = static_cast<int>(std::floor(ly));
    const float fx = lx - x0, fy = ly - y0;
    out[0] = out[1] = out[2] = out[3] = 0;
    for (int iy = 0; iy < 2; ++iy)
        for (int ix = 0; ix < 2; ++ix) {
            const float w = (ix ? fx : 1 - fx) * (iy ? fy : 1 - fy);
            if (w <= 0) continue;
            const Rgba8 p = src.pixelAt(x0 + ix, y0 + iy);
            out[0] += p.r / 255.0f * w;
            out[1] += p.g / 255.0f * w;
            out[2] += p.b / 255.0f * w;
            out[3] += p.a / 255.0f * w;
        }
}

} // namespace

ArtHistoryStroke::ArtHistoryStroke(Plane& target, Plane source, ArtHistorySettings s, Rect bounds, const Mask& selection, bool lockTransparency)
    : target_(target), source_(std::move(source)), s_(s), bounds_(bounds), selection_(selection), lock_(lockTransparency)
{
    const StyleParams p = params(s_.style);
    spacing_ = std::max(s_.size * p.spacing * (0.25f + 0.02f * s_.area), 0.25f);
    radius_ = std::max(s_.size * p.size * 0.5f, 0.5f);
    read_ = PixelSource::of(source_);
}

Rect ArtHistoryStroke::placeDab(float x, float y, float tx, float ty, float pressure)
{
    if (index_ >= kMaxDabs) return {};
    const StyleParams p = params(s_.style);
    const uint32_t i = index_++;
    ArtDab d;
    d.x = x + p.scatter * s_.size * signed01(s_.seed, i, 1);
    d.y = y + p.scatter * s_.size * signed01(s_.seed, i, 2);
    d.theta = std::atan2(ty, tx) + static_cast<float>(i) * p.curlDeg * std::numbers::pi_v<float> / 180.0f + p.scatter * signed01(s_.seed, i, 3);
    // La pression de l'événement vaut pour toutes ses touches, sans changer l'espacement.
    pressure = std::isfinite(pressure) ? std::clamp(pressure, 0.0f, 1.0f) : 1.0f;
    d.radius = s_.pressureSize ? pressure * radius_ : radius_;
    d.pressure = s_.pressureOpacity && s_.hardness == 1 ? pressure : 1.0f;
    if (d.radius <= 0 || d.pressure <= 0) return {};
    return stamp(d);
}

void ArtHistoryStroke::begin(float x, float y, float pressure)
{
    initialPressure_ = pressure;
    started_ = true;
    lastX_ = x;
    lastY_ = y;
    carry_ = 0;
    index_ = 0;
}

Rect ArtHistoryStroke::finish()
{
    if (!started_ || index_ > 0) return {};
    // Un clic sans mouvement : une touche horizontale, comme PhotoCraft sans second point
    const Rect r = placeDab(lastX_, lastY_, 1, 0, initialPressure_);
    dirty_ = dirty_.united(r);
    return r;
}

Rect ArtHistoryStroke::add(float x, float y, float pressure)
{
    if (!started_) {
        begin(x, y, pressure);
        return {};
    }
    const float dx = x - lastX_, dy = y - lastY_;
    const float len = std::hypot(dx, dy);
    if (len < 1e-6f) return {};
    Rect changed{};
    if (index_ == 0) changed = placeDab(lastX_, lastY_, dx, dy, initialPressure_); // première touche, dans le sens du trait
    float consumed = 0;
    while (carry_ + (len - consumed) >= spacing_) {
        consumed += spacing_ - carry_;
        if (consumed > len) break;
        const float t = consumed / len;
        changed = changed.united(placeDab(lastX_ + dx * t, lastY_ + dy * t, dx, dy, pressure));
        carry_ = 0;
    }
    carry_ += len - consumed;
    lastX_ = x;
    lastY_ = y;
    dirty_ = dirty_.united(changed);
    return changed;
}

Rect ArtHistoryStroke::stamp(const ArtDab& d)
{
    const float r = d.radius + 1;
    const int x0 = static_cast<int>(std::floor(d.x - r)), y0 = static_cast<int>(std::floor(d.y - r));
    const int x1 = static_cast<int>(std::ceil(d.x + r)), y1 = static_cast<int>(std::ceil(d.y + r));
    const Rect area = Rect{x0, y0, x1 - x0, y1 - y0}.intersected(bounds_);
    if (area.empty()) return {};
    if (const std::shared_ptr<const DocumentColor> c = target_.pixels.color()) return stampExact(d, area, *c);

    // Tolérance : la différence moyenne entre la source et le calque autour du départ de la touche
    if (s_.tolerance > 0) {
        double sum = 0;
        int count = 0;
        bool colourCounts = false;
        for (int y = static_cast<int>(std::floor(d.y - kStartRadius)); y <= static_cast<int>(std::floor(d.y + kStartRadius)); ++y)
            for (int x = static_cast<int>(std::floor(d.x - kStartRadius)); x <= static_cast<int>(std::floor(d.x + kStartRadius)); ++x) {
                const float cx = x + 0.5f, cy = y + 0.5f;
                if (std::hypot(cx - d.x, cy - d.y) > kStartRadius) continue;
                float sp[4];
                sample(source_, cx, cy, sp);
                if (sp[3] <= 0) continue;
                const Rgba8 dp = target_.pixelAt(x, y);
                const float da = dp.a / 255.0f;
                float colour = 0;
                for (int c = 0; c < 3; ++c) {
                    const float sv = sp[c] / sp[3];
                    const float dv = da > 0 ? (c == 0 ? dp.r : c == 1 ? dp.g : dp.b) / 255.0f / da : 0.0f;
                    colour += (sv - dv) * (sv - dv);
                }
                colour = std::sqrt(colour) * kToleranceScale;
                const float alpha = std::abs(sp[3] - da);
                colourCounts |= colour > alpha;
                sum += std::max(colour, alpha);
                ++count;
            }
        const float threshold = s_.tolerance * kToleranceScale;
        if (count == 0) return {}; // rien à comparer (hors de la source) : la touche n'y change rien (PhotoCraft #18336)
        if (count > 0) {
            const float mean = static_cast<float>(sum / count);
            if (mean < threshold || (colourCounts && mean == threshold)) return {};
        }
    }

    const Rect local = area.translated(-target_.x, -target_.y);
    std::vector<uint8_t> buf(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4);
    target_.pixels.readRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    const float c = std::cos(d.theta), sn = std::sin(d.theta);
    const float k0 = std::clamp(s_.opacity * d.pressure, 0.0f, 1.0f);
    bool wrote = false;
    for (int y = area.y; y < area.bottom(); ++y)
        for (int x = area.x; x < area.right(); ++x) {
            float k = coverageAt(d, x, y, s_.hardness) * k0;
            if (k <= 0) continue;
            if (!selection_.empty()) k *= selection_.at(x, y) / 255.0f;
            if (k <= 0) continue;
            // Lecture tournée : garde la distance au centre de la touche
            const float dx = x + 0.5f - d.x, dy = y + 0.5f - d.y;
            float sp[4];
            sample(source_, d.x + c * dx + sn * dy, d.y - sn * dx + c * dy, sp);
            if (sp[3] <= 0) continue; // une source transparente laisse le pixel tel quel
            uint8_t* p = &buf[(static_cast<size_t>(y - area.y) * static_cast<size_t>(area.w) + static_cast<size_t>(x - area.x)) * 4];
            const float da = p[3] / 255.0f;
            if (lock_ && da <= 0) continue;
            const float sa = sp[3] * k;
            if (s_.mode == BlendMode::Darken || s_.mode == BlendMode::Lighten) {
                // Dans le recouvrement, comparer les couleurs droites. Les produits croisés
                // permettent de rester en prémultiplié, même si la destination est transparente.
                for (int ch = 0; ch < 3; ++ch) {
                    const float src = sp[ch] * da, dst = p[ch] / 255.0f * sp[3];
                    const float blend = s_.mode == BlendMode::Darken ? std::min(src, dst) : std::max(src, dst);
                    sp[ch] = sp[ch] * (1 - da) + blend;
                }
            }
            if (lock_) {
                // La couleur se mêle en conservant l’alpha de départ.
                const float oa = sa + da * (1 - sa);
                for (int ch = 0; ch < 3; ++ch) {
                    const float straight = (sp[ch] * k + p[ch] / 255.0f * (1 - sa)) / std::max(oa, 1e-6f);
                    p[ch] = static_cast<uint8_t>(std::lround(std::clamp(straight * da, 0.0f, 1.0f) * 255));
                }
            } else {
                for (int ch = 0; ch < 4; ++ch) p[ch] = static_cast<uint8_t>(std::lround(std::clamp(sp[ch] * k + p[ch] / 255.0f * (1 - sa), 0.0f, 1.0f) * 255));
            }
            wrote = true;
        }
    if (!wrote) return {};
    target_.pixels.writeRect(local, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
    return area;
}

// Les quatre modes de couleur de la Forme d'historique artistique travaillent directement sur les
// couches Lab ou CMJN (#18330). Un fond transparent laisse la couleur de la source intacte.
static void blendArtSample(BlendMode mode, ColorMode space, const float* base, float* sample)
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

Rect ArtHistoryStroke::stampExact(const ArtDab& d, Rect area, const DocumentColor& c)
{
    const auto n = static_cast<size_t>(c.format.channels()), a = n - 1;
    // Lecture bilinéaire : couleurs droites du document, alpha
    const auto sampleAt = [&](float sx, float sy) {
        const float lx = sx - 0.5f, ly = sy - 0.5f;
        const int x0 = static_cast<int>(std::floor(lx)), y0 = static_cast<int>(std::floor(ly));
        const float fx = lx - static_cast<float>(x0), fy = ly - static_cast<float>(y0);
        std::array<float, 5> o{};
        for (int iy = 0; iy < 2; ++iy)
            for (int ix = 0; ix < 2; ++ix) {
                const float w = (ix ? fx : 1 - fx) * (iy ? fy : 1 - fy);
                if (w <= 0) continue;
                float p[5];
                read_.read(c, x0 + ix, y0 + iy, p);
                for (size_t k = 0; k < a; ++k) o[k] += p[k] * p[a] * w;
                o[a] += p[a] * w;
            }
        if (o[a] > 0)
            for (size_t k = 0; k < a; ++k) o[k] /= o[a];
        return o;
    };
    // Tolérance : la différence moyenne entre la source et le calque autour du départ de la touche, en RVB
    if (s_.tolerance > 0) {
        double sum = 0;
        int count = 0;
        bool colourCounts = false;
        for (int y = static_cast<int>(std::floor(d.y - kStartRadius)); y <= static_cast<int>(std::floor(d.y + kStartRadius)); ++y)
            for (int x = static_cast<int>(std::floor(d.x - kStartRadius)); x <= static_cast<int>(std::floor(d.x + kStartRadius)); ++x) {
                const float cx = static_cast<float>(x) + 0.5f, cy = static_cast<float>(y) + 0.5f;
                if (std::hypot(cx - d.x, cy - d.y) > kStartRadius) continue;
                const std::array<float, 5> sp = sampleAt(cx, cy);
                if (sp[a] <= 0) continue;
                float dp[5];
                readNative(target_.pixels, c, {x - target_.x, y - target_.y, 1, 1}, dp);
                const std::array<float, 4> sv = pixelToRgba(c.format, sp.data(), c.cmyk.get());
                const std::array<float, 4> dv = dp[a] > 0 ? pixelToRgba(c.format, dp, c.cmyk.get()) : std::array<float, 4>{};
                float colour = 0;
                for (size_t k = 0; k < 3; ++k) colour += (sv[k] - dv[k]) * (sv[k] - dv[k]);
                colour = std::sqrt(colour) * kToleranceScale;
                const float alpha = std::abs(sp[a] - dp[a]);
                colourCounts |= colour > alpha;
                sum += std::max(colour, alpha);
                ++count;
            }
        const float threshold = s_.tolerance * kToleranceScale;
        if (count == 0) return {}; // rien à comparer (hors de la source) : la touche n'y change rien (PhotoCraft #18336)
        if (count > 0) {
            const float mean = static_cast<float>(sum / count);
            if (mean < threshold || (colourCounts && mean == threshold)) return {};
        }
    }
    const float cs = std::cos(d.theta), sn = std::sin(d.theta), k0 = std::clamp(s_.opacity * d.pressure, 0.0f, 1.0f);
    const Rect local = area.translated(-target_.x, -target_.y);
    bool wrote = false;
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
            std::vector<float> px(static_cast<size_t>(part.w) * static_cast<size_t>(part.h) * n);
            readNative(target_.pixels, c, part, px.data());
            std::optional<NativeTileWriter> writer;
            for (int ly = part.y; ly < part.bottom(); ++ly)
                for (int lx = part.x; lx < part.right(); ++lx) {
                    const int x = lx + target_.x, y = ly + target_.y;
                    float k = coverageAt(d, x, y, s_.hardness) * k0;
                    if (k > 0 && !selection_.empty()) k *= static_cast<float>(selection_.at(x, y)) / 255.0f;
                    if (k <= 0) continue;
                    // Lecture tournée : garde la distance au centre de la touche
                    const float dx = static_cast<float>(x) + 0.5f - d.x, dy = static_cast<float>(y) + 0.5f - d.y;
                    auto sp = sampleAt(d.x + cs * dx + sn * dy, d.y - sn * dx + cs * dy);
                    if (sp[a] <= 0) continue; // une source transparente laisse le pixel tel quel
                    float* p = &px[(static_cast<size_t>(ly - part.y) * static_cast<size_t>(part.w) + static_cast<size_t>(lx - part.x)) * n];
                    if (lock_ && p[a] <= 0) continue;
                    if (s_.mode == BlendMode::Darken || s_.mode == BlendMode::Lighten) {
                        // En CMJN une encre plus dense assombrit la couleur.
                        const bool minimum = (s_.mode == BlendMode::Darken) != (c.format.mode == ColorMode::Cmyk);
                        for (size_t q = 0; q < a; ++q) {
                            const float blended = minimum ? std::min(p[q], sp[q]) : std::max(p[q], sp[q]);
                            sp[q] = std::lerp(sp[q], blended, p[a]);
                        }
                    } else if (s_.mode != BlendMode::Normal) blendArtSample(s_.mode, c.format.mode, p, sp.data());
                    const float sa = sp[a] * k, under = p[a] * (1 - sa), oa = sa + under;
                    for (size_t q = 0; q < a; ++q) p[q] = (sp[q] * sa + p[q] * under) / oa;
                    if (!lock_) p[a] = oa;
                    if (!writer) writer.emplace(target_.pixels, c, tx, ty);
                    writer->set(lx - tx * kTile, ly - ty * kTile, p);
                    wrote = true;
                }
        }
    return wrote ? area : Rect{};
}

std::vector<ArtDab> placeArtDabs(const std::vector<PointF>& points, const ArtHistorySettings& s)
{
    // Même marche que le trait, sans peindre : sert aux tests
    std::vector<ArtDab> out;
    if (points.empty()) return out;
    const StyleParams p = params(s.style);
    const float spacing = std::max(s.size * p.spacing * (0.25f + 0.02f * s.area), 0.25f);
    const float radius = std::max(s.size * p.size * 0.5f, 0.5f);
    uint32_t i = 0;
    const auto emit = [&](float x, float y, float tx, float ty) {
        ArtDab d;
        d.x = x + p.scatter * s.size * signed01(s.seed, i, 1);
        d.y = y + p.scatter * s.size * signed01(s.seed, i, 2);
        d.theta = std::atan2(ty, tx) + static_cast<float>(i) * p.curlDeg * std::numbers::pi_v<float> / 180.0f + p.scatter * signed01(s.seed, i, 3);
        d.radius = radius;
        out.push_back(d);
        ++i;
    };
    emit(points[0].x, points[0].y, 1, 0);
    float carry = 0;
    for (size_t k = 1; k < points.size() && out.size() < kMaxDabs; ++k) {
        const float dx = points[k].x - points[k - 1].x, dy = points[k].y - points[k - 1].y;
        const float len = std::hypot(dx, dy);
        if (len < 1e-6f) continue;
        float consumed = 0;
        while (carry + (len - consumed) >= spacing) {
            consumed += spacing - carry;
            if (consumed > len) break;
            emit(points[k - 1].x + dx * consumed / len, points[k - 1].y + dy * consumed / len, dx, dy);
            carry = 0;
        }
        carry += len - consumed;
    }
    return out;
}

} // namespace img

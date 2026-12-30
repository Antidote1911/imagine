#include "filterlayer.h"

#include "depthlink.h"
#include "displacelink.h"
#include "filter.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace img {

namespace {

int gaussianReach(float sigma)
{
    if (sigma < 0.05f) return 0;
    if (sigma <= 4) return std::max(3, static_cast<int>(std::ceil(3 * sigma)));
    int sum = 0;
    for (const int width : boxesForGauss(sigma, 3)) sum += width / 2;
    return sum;
}

DenoiseSpec denoiseOf(const FilterLayer& f)
{
    DenoiseSpec d;
    d.strength = f.params[0];
    d.preserve = f.params[1];
    d.color = f.params[2];
    d.sharpen = f.more[0];
    d.jpeg = f.more[1] != 0;
    d.advanced = f.more[2] != 0;
    for (size_t i = 0; i < d.rgb.size(); ++i) d.rgb[i] = {f.more[3 + 2 * i], f.more[4 + 2 * i]};
    return d;
}

} // namespace

size_t FilterLayer::moreCount(Kind kind)
{
    switch (kind) {
    case Kind::SmartBlur:
    case Kind::Pointillize: return 1;
    case Kind::ColorHalftone: return 2;
    case Kind::OilPaint: return 4;
    case Kind::ReduceNoise:
    case Kind::LensBlur: return 9;
    case Kind::Custom: return 24;
    default: return 0;
    }
}

bool FilterLayer::configurable() const
{
    using enum Kind;
    return kind != Blur && kind != BlurMore && kind != Sharpen && kind != SharpenMore && kind != SharpenEdges && kind != Despeckle && kind != FindEdges && kind != Solarize &&
        kind != Facet && kind != Fragment && kind != NtscColors;
}

bool FilterLayer::seeded() const
{
    using enum Kind;
    return kind == AddNoise || kind == Crystallize || kind == Mezzotint || kind == Diffuse || kind == Wind || kind == Pointillize || kind == LensBlur;
}

bool FilterLayer::valid() const
{
    using enum Kind;
    const auto [a, b, c] = params;
    const auto integer = [](float v, float lo, float hi) { return v >= lo && v <= hi && v == std::floor(v); };
    const auto within = [](float v, float lo, float hi) { return v >= lo && v <= hi; };
    if (kind >= Count || more.size() != moreCount(kind) || (displacement && kind != Displace) || (depth != nullptr) != (kind == LensBlur && more[1] == 2) || (!seeded() && seed)) return false;
    if (kind != SmartSharpen && (tones != SharpenTones{} || remove != SharpenBlur::Gaussian)) return false;
    if (remove > SharpenBlur::Motion || angle < -180 || angle > 180 || (remove != SharpenBlur::Motion && angle != 0)) return false;
    switch (kind) {
    case GaussianBlur:
    case HighPass: return a >= 0.1f && a <= 1000 && b == 0 && c == 0;
    case BoxBlur: return integer(a, 1, 2000) && b == 0 && c == 0;
    case MotionBlur: return integer(a, -360, 360) && integer(b, 1, 2000) && c == 0;
    case SurfaceBlur: return integer(a, 1, 100) && integer(b, 2, 255) && c == 0;
    case UnsharpMask: return integer(a, 1, 500) && b >= 0.1f && b <= 1000 && integer(c, 0, 255);
    case SmartSharpen: return integer(a, 1, 500) && b >= 0.1f && b <= 64 && integer(c, 0, 100) && tones[0].valid() && tones[1].valid();
    case AddNoise: return a >= 0.1f && a <= 400 && integer(b, 0, 1) && integer(c, 0, 1);
    case Median: return integer(a, 1, 500) && b == 0 && c == 0;
    case DustAndScratches: return integer(a, 1, 500) && integer(b, 0, 255) && c == 0;
    case Mosaic: return integer(a, 2, 200) && b == 0 && c == 0;
    case Emboss: return integer(a, -180, 180) && integer(b, 1, 100) && integer(c, 1, 500);
    case Minimum:
    case Maximum: return a >= 0.2f && a <= 500 && integer(b, 0, 1) && c == 0;
    case Displace: return a >= -999 && a <= 999 && b >= -999 && b <= 999 && c == 0 && (!displacement || displacement->link);
    case Crystallize: return a >= 2 && a <= 300 && b == 0 && c == 0; // moins de 3 : seulement dans un aperçu réduit
    case Mezzotint: return integer(a, 0, 9) && b == 0 && c == 0;
    case Diffuse: return integer(a, 0, 3) && b == 0 && c == 0;
    case TraceContour: return integer(a, 0, 255) && integer(b, 0, 1) && c == 0;
    case Wind: return integer(a, 0, 2) && integer(b, 0, 1) && c == 0;
    case HsbHsl: return integer(a, 0, 2) && integer(b, 0, 2) && c == 0;
    case SmartBlur: return a >= 0.1f && a <= 100 && b >= 0.1f && b <= 100 && integer(c, 0, 2) && integer(more[0], 0, 2);
    case Custom: return integer(a, 1, 9999) && integer(b, -9999, 9999) && integer(c, -999, 999) && std::ranges::all_of(more, [&](float v) { return integer(v, -999, 999); });
    case ColorHalftone: // moins de 4 : seulement dans un aperçu réduit
        return a >= 1 && a <= 127 && integer(b, -10000, 10000) && integer(c, -10000, 10000) && integer(more[0], -10000, 10000) && integer(more[1], -10000, 10000);
    case Pointillize: return a >= 2 && a <= 300 && within(b, 0, 1) && within(c, 0, 1) && within(more[0], 0, 1);
    case ReduceNoise:
        return within(a, 0, 10) && within(b, 0, 100) && within(c, 0, 100) && within(more[0], 0, 100) && integer(more[1], 0, 1) && integer(more[2], 0, 1) &&
            within(more[3], 0, 10) && within(more[4], 0, 100) && within(more[5], 0, 10) && within(more[6], 0, 100) && within(more[7], 0, 10) && within(more[8], 0, 100);
    case OilPaint:
        return within(a, 0.1f, 10) && within(b, 0, 10) && within(c, 0.1f, 10) && within(more[0], 0, 10) && integer(more[1], 0, 1) && within(more[2], -180, 180) &&
            within(more[3], 0, 10);
    case LensBlur:
        return within(a, 0, 100) && integer(b, 0, 5) && within(c, 0, 100) && within(more[0], 0, 360) && integer(more[1], 0, 2) && within(more[2], 0, 255) &&
            integer(more[3], 0, 1) && within(more[4], 0, 100) && within(more[5], 0, 255) && within(more[6], 0, 100) && integer(more[7], 0, 1) && integer(more[8], 0, 1);
    default: return a == 0 && b == 0 && c == 0;
    }
}

int FilterLayer::reach() const
{
    if (!valid()) return 0;
    using enum Kind;
    const auto [a, b, c] = params;
    switch (kind) {
    case AddNoise:
    case Mezzotint:
    case HsbHsl:
    case NtscColors:
    case Solarize: return 0;
    case Diffuse:
    case TraceContour:
    case BlurMore:
    case FindEdges: return 1;
    case Despeckle:
    case Facet:
    case Sharpen:
    case SharpenMore: return 2;
    case Fragment: return 4;
    case Wind: return a == 2 ? 1 << 20 : a == 1 ? 41 : 17; // la plus longue traînée, et le pixel qui en dit le contour ; Décalage tourne des lignes entières
    // Une cellule du bord prend la moyenne de ses pixels : il les faut tous, à 1,28 cellule au plus de son point
    case Crystallize: return static_cast<int>(std::ceil(2.6f * a)) + 2;
    case SharpenEdges:
    case Blur: return 3;
    case GaussianBlur:
    case HighPass: {
        if (kind == GaussianBlur && a < 1) return 3;
        if (kind == GaussianBlur ? a <= 4 : a < 64) return static_cast<int>(std::ceil(3 * a));
        int sum = 0;
        for (const int width : boxesForGauss(a, 3)) sum += width / 2;
        return sum;
    }
    case MotionBlur: return static_cast<int>(std::ceil(b / 2)) + 1;
    case Emboss: return static_cast<int>(b);
    case UnsharpMask: return static_cast<int>(std::ceil(3 * b));
    case SmartSharpen: {
        int reach = static_cast<int>(std::ceil(3 * b));
        if (remove == SharpenBlur::Lens) reach = static_cast<int>(std::ceil(b)) + 1;
        if (remove == SharpenBlur::Motion) reach = static_cast<int>(std::ceil(b / 2)) + 1;
        for (const auto& t : tones)
            if (t.fade) reach = std::max(reach, 3 * t.radius);
        return reach;
    }
    case Mosaic: return static_cast<int>(a) - 1;
    case SmartBlur: return more[0] == 1 ? 1 : static_cast<int>(std::ceil(a)); // Contour seul lit un voisin
    case Custom: return 2;
    case ColorHalftone: return static_cast<int>(std::ceil(1.5f * a)) + 2; // d'un pixel au centre de son point, puis à ses cinq prélèvements
    case Pointillize: return static_cast<int>(std::ceil(0.8f * a)) + 2;   // le plus grand point
    case ReduceNoise: {
        // Chaque lissage guidé lit deux fois son rayon ; les rayons sont ceux de reduceNoise
        const DenoiseSpec d = denoiseOf(*this);
        constexpr int kBlockReach = 8; // l'artefact JPEG se répartit sur quatre pixels de part et d'autre d'un bloc, puis s'adoucit
        const auto guided = [](float strength) { return strength <= 0 ? 0 : 2 * std::min(static_cast<int>(std::lround(1 + strength * 0.4f)), 5); };
        int channels = 0;
        if (d.advanced)
            for (const auto& one : d.rgb) channels = std::max(channels, guided(one.strength));
        const int color = d.color > 0 ? 2 * std::min(static_cast<int>(std::lround(1 + d.color * 0.08f)), 9) : 0;
        return channels + (d.jpeg ? kBlockReach : 0) + guided(d.strength) + std::max(color, d.sharpen > 0 ? 3 : 0);
    }
    case OilPaint: // couleur nettoyée ou contour et directions lissées, touche, relief
        return std::max(gaussianReach(b * 0.4f), 1 + gaussianReach(1.4f + b * 0.25f)) + static_cast<int>(std::ceil(1.5f + a * 2)) + 3 + (more[1] != 0 ? 1 : 0);
    case LensBlur: return static_cast<int>(std::ceil(a));
    case Displace: return static_cast<int>(std::ceil(std::max(std::abs(a), std::abs(b)) * 1.28f)) + 2;
    default: return static_cast<int>(std::ceil(a));
    }
}

bool FilterLayer::local() const
{
    if (!valid()) return false;
    using enum Kind;
    switch (kind) {
    case GaussianBlur: return params[0] <= 4;
    case HighPass: return params[0] < 64;
    case Wind: return params[0] != 2; // Décalage lit des lignes entières
    case SurfaceBlur: return params[0] < 10;
    case SmartSharpen: return remove != SharpenBlur::Lens && !tones[0].fade && !tones[1].fade;
    case BoxBlur:
    case Displace: // des positions en virgule flottante, comptées depuis le coin de l'image : apply les reprend avec whole
    case ReduceNoise:
    case OilPaint:
    case LensBlur: return false;
    default: return true;
    }
}

Rect FilterLayer::source(Rect part, Rect whole) const
{
    if (!valid() || part.empty()) return whole;
    using enum Kind;
    const int around = reach();
    if (local() || kind == Displace) return Rect{part.x - around, part.y - around, part.w + 2 * around, part.h + 2 * around}.intersected(whole);
    // Une somme qui glisse part du bord gauche ou du haut : ce qui suit la portée ne change rien, ce qui précède si
    if (kind == GaussianBlur || kind == BoxBlur || kind == HighPass || kind == ReduceNoise || kind == OilPaint)
        return Rect{whole.x, whole.y, part.right() + around - whole.x, part.bottom() + around - whole.y}.intersected(whole);
    // Les sommes de Flou de l'objectif courent sur chaque ligne, depuis son début
    if (kind == LensBlur) return Rect{whole.x, part.y - around, part.right() + around - whole.x, part.h + 2 * around}.intersected(whole);
    if (kind != SurfaceBlur) return whole;
    // Les sommes par rang se font par carreaux, comptés depuis le coin : ceux de part, entiers, avec leur portée
    const auto tile = [](int at) { return at / kSurfaceTile * kSurfaceTile; };
    const int left = whole.x + tile(std::max(0, tile(part.x - whole.x) - around)), top = whole.y + tile(std::max(0, tile(part.y - whole.y) - around));
    const int right = whole.x + tile(part.right() - whole.x + kSurfaceTile - 1) + around, bottom = whole.y + tile(part.bottom() - whole.y + kSurfaceTile - 1) + around;
    return Rect{left, top, right - left, bottom - top}.intersected(whole);
}

FilterLayer FilterLayer::reduced(double scale) const
{
    FilterLayer out = *this;
    if (!valid() || scale >= 1) return out;
    using enum Kind;
    const float k = static_cast<float>(scale);
    const auto whole = [k](float v, float least) { return std::max(least, std::round(v * k)); };
    auto& [a, b, c] = out.params;
    // Les filtres sans réglage deviennent celui dont ils sont un cas particulier
    const auto sharpen = [&](float amount, float radius, float threshold) {
        out.kind = UnsharpMask;
        out.params = {amount, std::max(0.1f, radius * k), threshold};
    };
    switch (kind) {
    case Blur:
    case BlurMore:
        out.kind = GaussianBlur;
        a = std::max(0.1f, (kind == Blur ? 0.6f : 0.8f) * k);
        break;
    case Sharpen: sharpen(60, 0.5f, 0); break;
    case SharpenMore: sharpen(150, 0.6f, 0); break;
    case SharpenEdges: sharpen(100, 0.8f, 6); break;
    case Despeckle:
        out.kind = SurfaceBlur;
        out.params = {1, 12, 0};
        break;
    case GaussianBlur:
    case HighPass: a = std::max(0.1f, a * k); break;
    case AddNoise: a = std::max(0.1f, a * k); break; // atténué comme la moyenne des pixels qu'il remplace
    case BoxBlur:
    case SurfaceBlur:
    case Median:
    case DustAndScratches: a = whole(a, 1); break;
    case Mosaic: a = whole(a, 2); break;
    case MotionBlur:
    case Emboss: b = whole(b, 1); break;
    case UnsharpMask: b = std::max(0.1f, b * k); break;
    case SmartSharpen:
        b = std::max(0.1f, b * k);
        for (auto& t : out.tones) t.radius = static_cast<int>(whole(static_cast<float>(t.radius), 1));
        break;
    case Minimum:
    case Maximum: a = std::max(0.2f, a * k); break;
    case Displace:
        a *= k;
        b *= k;
        if (displacement) {
            Displacement d = *displacement;
            const auto edge = [scale](int v) { return static_cast<int>(std::lround(v * scale)); };
            const Rect r = d.link->frame;
            d.link->frame = {edge(r.x), edge(r.y), std::max(1, edge(r.right()) - edge(r.x)), std::max(1, edge(r.bottom()) - edge(r.y))};
            out.displacement = std::make_shared<const Displacement>(std::move(d));
        }
        break;
    case Crystallize: a = std::max(2.f, a * k); break;
    case SmartBlur: a = std::max(0.1f, a * k); break;
    case ColorHalftone: a = std::max(1.f, a * k); break;
    case Pointillize: a = std::max(2.f, a * k); break;
    case ReduceNoise: // une image réduite a déjà perdu de son bruit
        a *= k;
        c *= k;
        out.more[0] *= k;
        out.more[1] = 0;
        for (const size_t i : {3, 5, 7}) out.more[i] *= k;
        break;
    case LensBlur:
        a *= k;
        out.more[6] *= k;
        if (depth) out.depth = reducedDepth(*depth, scale);
        break;
    default: break; // sans longueur, ou d'un motif qui n'a de sens qu'en pleine taille
    }
    return out;
}

void FilterLayer::apply(std::vector<float>& px, Rect area, SampleType sample, int x, int y, Rect whole) const
{
    if (area.empty() || !valid() || px.size() != static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4) return;
    using enum Kind;
    const int w = area.w, h = area.h;
    // Les tuiles se composent déjà sur tous les cœurs : relancer des fils dans chacune, à chaque passe, coûte plus que le calcul.
    // Une grande marge fait une zone qui les mérite.
    constexpr int kSmall = kTile + 2 * 64;
    std::optional<SerialScope> alone;
    if (static_cast<int64_t>(w) * h <= kSmall * kSmall) alone.emplace();
    const auto [a, b, c] = params;
    switch (kind) {
    case Blur: basicBlur(px, nullptr, w, h, {ColorMode::Rgb, sample}, false); break;
    case BlurMore: blurMore(px, w, h); break;
    case GaussianBlur: gaussianBlur(px, w, h, a); break;
    case BoxBlur: boxBlur(px, w, h, static_cast<int>(a)); break;
    case MotionBlur: motionBlur(px, w, h, a, b); break;
    case SurfaceBlur: surfaceBlur(px, w, h, static_cast<int>(a), b, true); break;
    case Sharpen: unsharpMask(px, w, h, 60, 0.5f, 0, true); break;
    case SharpenMore: unsharpMask(px, w, h, 150, 0.6f, 0, true); break;
    case SharpenEdges: unsharpMask(px, w, h, 100, 0.8f, 6, true); break;
    case UnsharpMask: unsharpMask(px, w, h, a, b, c, true); break;
    case SmartSharpen: smartSharpen(px, w, h, a, b, c, tones, remove, angle); break;
    case AddNoise: addNoise(px, w, h, area.x, area.y, a, b != 0, c != 0, seed); break;
    case Despeckle: surfaceBlur(px, w, h, 2, 12, true); break;
    case Median: median(px, w, h, static_cast<int>(a), -1, true); break;
    case DustAndScratches: median(px, w, h, static_cast<int>(a), b, true); break;
    case Mosaic: mosaic(px, w, h, area.x, area.y, static_cast<int>(a)); break;
    case Emboss: emboss(px, w, h, a, b, c); break;
    case FindEdges: findEdges(px, w, h); break;
    case Solarize: solarize(px, w, h); break;
    case HighPass: highPass(px, w, h, a); break;
    case Minimum:
    case Maximum: minMax(px, w, h, kind == Minimum && b == 0 ? std::max(1.f, a) : a, kind == Maximum, b != 0); break; // PhotoCraft #30889
    case Facet: facet(px, w, h); break;
    case Fragment: fragment(px, w, h); break;
    case Crystallize: crystallize(px, w, h, area.x, area.y, a, seed); break;
    case Mezzotint: mezzotint(px, w, h, area.x, area.y, static_cast<MezzotintType>(static_cast<int>(a)), seed); break;
    case Diffuse: diffuse(px, w, h, area.x, area.y, static_cast<DiffuseMode>(static_cast<int>(a)), seed); break;
    case TraceContour: traceContour(px, w, h, a, b != 0, sample); break;
    case Wind: wind(px, w, h, area.x, area.y, static_cast<WindMethod>(static_cast<int>(a)), b == 0, seed); break;
    case HsbHsl: hsbHsl(px, w, h, static_cast<HsbModel>(static_cast<int>(a)), static_cast<HsbModel>(static_cast<int>(b)), sample == SampleType::U8); break;
    case NtscColors: ntscColors(px, w, h); break;
    case SmartBlur: smartBlur(px, w, h, a, b, static_cast<int>(c), static_cast<SmartBlurMode>(static_cast<int>(more[0]))); break;
    case Custom: {
        std::array<float, 25> kernel{c};
        std::copy(more.begin(), more.end(), kernel.begin() + 1);
        customKernel(px, w, h, kernel, a, b, sample == SampleType::U8);
        break;
    }
    case ColorHalftone: {
        const float angles[3] = {b, c, more[0]};
        colorHalftone(px, w, h, a, angles, area.x, area.y);
        break;
    }
    case Pointillize: {
        float ground[3] = {b, c, more[0]};
        if (sample == SampleType::F32)
            for (float& v : ground) v = srgbToLinear(v);
        pointillize(px, w, h, area.x, area.y, a, seed, ground);
        break;
    }
    case ReduceNoise: reduceNoise(px, w, h, area.x, area.y, denoiseOf(*this)); break;
    case OilPaint: oilPaint(px, w, h, area.x, area.y, {a, b, c, more[0], more[1] != 0, more[2], more[3]}); break;
    case LensBlur: {
        LensSpec l;
        l.radius = a;
        l.blades = static_cast<int>(b) + 3;
        l.curvature = c;
        l.rotation = more[0];
        l.depth = more[1] == 1 ? LensSpec::Depth::Transparency : depth ? LensSpec::Depth::Map : LensSpec::Depth::None;
        l.focal = more[2];
        l.invert = more[3] != 0;
        l.brightness = more[4];
        l.threshold = more[5];
        l.noise = more[6];
        l.gaussian = more[7] != 0;
        l.mono = more[8] != 0;
        l.seed = seed;
        std::vector<float> black; // sans couche noire : les valeurs au-delà du blanc restent, en 32 bits
        const std::vector<float> map = depth ? depth->read(area, x, y) : std::vector<float>();
        lensBlur(px, black, {ColorMode::Rgb, sample}, w, h, area.x, area.y, l, depth ? &map : nullptr);
        break;
    }
    case Count: break;
    case Displace:
        if (whole.empty()) whole = area;
        if (!displacement) displaceBySelf(px, w, h, sample, a, b, area.x - whole.x, area.y - whole.y);
        else if (const auto map = displacementMap(*displacement))
            displacePlaced(px, w, h, {0, 0, w, h}, displacement->link->frame.translated(x - whole.x, y - whole.y), *map, a, b, false, 1, area.x - whole.x, area.y - whole.y);
        break;
    }
}

} // namespace img

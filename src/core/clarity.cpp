#include "clarity.h"

#include "color.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace img {

namespace {

using Px = std::array<float, 4>;

// Échelle fine de la Clarté : deux passes de boîte de ce rayon (une tente du double)
constexpr int kDetailRadius = 4;
// Échelle moyenne de la Clarté négative : deux passes de boîte de ce rayon
constexpr int kMidRadius = 25;
// Échelle large : la médiane sur autant de pixels de chaque côté, le long de la ligne puis de la colonne
constexpr int kWideRadius = 128;
// Clarté +100 sur l'écart à l'échelle fine, là où le pixel est plus clair que son voisinage
constexpr float kDetailGainUp = 0.92f;
// Clarté +100 là où il est plus sombre : k · d^p, d en niveaux 8 bits (un bord profond s'assombrit plus qu'en proportion)
constexpr float kDetailDownScale = 0.0795f;
constexpr float kDetailDownPower = 1.585f;
// Gains de la Clarté +100 sur l'écart au niveau typique alentour, plus clair et plus sombre
constexpr float kWideGainUp = 0.137f;
constexpr float kWideGainDown = 0.196f;
// Gains de la Clarté -100 sur les écarts fin et moyen, plus clair et plus sombre
constexpr float kSoftDetailUp = 0.22f;
constexpr float kSoftDetailDown = 0.10f;
constexpr float kSoftMidUp = 0.299f;
constexpr float kSoftMidDown = 0.329f;
// Classes d'histogramme de la médiane large (luminance 0 à 1 ; au-delà, les extrémités)
constexpr int kBins = 1024;
// Les courbes de la Correction du voile dépendent de la couche la plus sombre rapportée à la couleur du voile
// (lumière linéaire), en ces points ; droites entre eux, plates au-delà
constexpr float kHazeKnots[4] = {0.0802f, 0.1646f, 0.2159f, 0.4508f};

// Un réglage mesuré de la Correction du voile : l'exposant e et ln q en chaque point de kHazeKnots
struct Curve {
    float exponent;
    float logScale[4];
};
constexpr Curve kDehaze50{0.88f, {0.0416f, 0.0767f, 0.0981f, 0.2176f}};
constexpr Curve kDehaze100{0.72f, {0.0606f, 0.1103f, 0.1506f, 0.3645f}};
constexpr Curve kHaze50{1.36f, {-0.2033f, -0.2771f, -0.3219f, -0.3925f}};
constexpr Curve kHaze100{0.875f, {-0.8527f, -1.2207f, -1.2825f, -2.0213f}};

// Les sommes des flous sont des nombres entiers de pas de 2^-24 : exactes, l'ordre de la somme ne compte pas
constexpr double kFixed = 16777216.0;
// Valeurs bornées avant les sommes : une passe d'une fenêtre de 51 valeurs de 1e8 · 2^24, doublée pour l'arrondi, tient
// dans 64 bits. La luminance propre d'un pixel est bornée de même : un aplat garde sa valeur, si claire soit-elle.
constexpr double kFixedLimit = 1.0e8;

// Un curseur (-100 à 100) en fraction ; 0 pour une valeur qui n'est pas finie
float amount(float v) { return std::isfinite(v) ? std::clamp(v, -100.f, 100.f) / 100.f : 0.f; }

// En 32 bits une valeur peut dépasser 1 (hautes lumières) mais pas descendre sous 0 : un pixel sombre près d'une
// haute lumière prendrait sinon une couleur négative
float clip(float v, bool hdr) { return hdr ? std::max(v, 0.f) : std::clamp(v, 0.f, 1.f); }

float coverage(const Px& p) { return std::isfinite(p[3]) ? std::clamp(p[3], 0.f, 1.f) : 0.f; }

float luma(const Px& p) { return 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]; }

int64_t fixed(float v)
{
    if (std::isnan(v)) return 0;
    // L'arrondi au plus proche (la moitié loin de 0) sans appel : un float fois 2^24 plus 0,5 est exact en double
    const double x = std::clamp(static_cast<double>(v), -kFixedLimit, kFixedLimit) * kFixed;
    return x >= 0 ? static_cast<int64_t>(x + 0.5) : -static_cast<int64_t>(0.5 - x);
}

// sum / n arrondi : de nouveau un entier, le même quel que soit l'ordre de la somme
inline int64_t meanOf(int64_t sum, int64_t n)
{
    const int64_t a = 2 * sum + n, b = 2 * n;
    int64_t q = a / b;
    if (a % b != 0 && a < 0) --q;
    return q;
}

// Le rayon d'une moyenne de boîte. Celui de la pleine taille est connu à la compilation (Fixed) : la division de meanOf devient
// une multiplication
template <int R> struct Fixed {
    static constexpr int radius = R;
};
struct Varying { // image réduite
    int radius;
};

// Le rayon qui garde, dans l'image réduite, la largeur de deux passes de boîte : leur variance va comme R (R + 1)
int reducedBox(int radius, int reduced)
{
    const double k = static_cast<double>(radius) * (radius + 1) / std::pow(4.0, reduced);
    return static_cast<int>(std::lround((std::sqrt(1 + 4 * k) - 1) / 2));
}
int reducedWide(int reduced) { return std::max(1, kWideRadius >> std::min(reduced, 30)); }

// Moyenne sur la fenêtre de 2R + 1 valeurs de chaque ligne, les bouts de la ligne répétés au-delà
template <class Box> void boxRows(const int64_t* src, int64_t* out, int w, int h, Box box)
{
    const int R = box.radius;
    const int64_t n = 2 * R + 1;
    for (int y = 0; y < h; ++y) {
        const int64_t* row = src + static_cast<size_t>(y) * static_cast<size_t>(w);
        int64_t* dst = out + static_cast<size_t>(y) * static_cast<size_t>(w);
        const auto at = [&](int i) { return row[std::clamp(i, 0, w - 1)]; };
        int64_t sum = 0;
        for (int i = -R; i <= R; ++i) sum += at(i);
        for (int x = 0; x < w; ++x) {
            dst[x] = meanOf(sum, n);
            sum += at(x + R + 1) - at(x - R);
        }
    }
}

// Moyenne sur la fenêtre de 2R + 1 valeurs de chaque colonne, les lignes du haut et du bas répétées
template <class Box> void boxCols(const int64_t* src, int64_t* out, int w, int h, Box box)
{
    const int R = box.radius;
    const int64_t n = 2 * R + 1;
    const auto row = [&](int y) { return src + static_cast<size_t>(std::clamp(y, 0, h - 1)) * static_cast<size_t>(w); };
    std::vector<int64_t> sum(static_cast<size_t>(w), 0);
    for (int y = -R; y <= R; ++y) {
        const int64_t* v = row(y);
        for (int x = 0; x < w; ++x) sum[static_cast<size_t>(x)] += v[x];
    }
    for (int y = 0; y < h; ++y) {
        int64_t* dst = out + static_cast<size_t>(y) * static_cast<size_t>(w);
        for (int x = 0; x < w; ++x) dst[x] = meanOf(sum[static_cast<size_t>(x)], n);
        const int64_t *add = row(y + R + 1), *sub = row(y - R);
        for (int x = 0; x < w; ++x) sum[static_cast<size_t>(x)] += add[x] - sub[x];
    }
}

// Deux passes d'une moyenne de boîte de (2R + 1)² (une tente de rayon 2R), exactes en nombres entiers ; sur place,
// spare sert d'intermédiaire
template <class Box> void tent(std::vector<int64_t>& values, std::vector<int64_t>& spare, int w, int h, Box box)
{
    for (int pass = 0; pass < 2; ++pass) {
        boxRows(values.data(), spare.data(), w, h, box);
        boxCols(spare.data(), values.data(), w, h, box);
    }
}

// Moyenne en tente de values pondérée par la couverture (l'alpha de chaque pixel) ; la valeur même du pixel là où
// rien n'est couvert alentour
template <class Box> std::vector<float> weightedMean(const Px* px, const std::vector<float>& values, int w, int h, Box box)
{
    std::vector<int64_t> weighted(values.size()), spare(values.size());
    bool opaque = true;
    for (size_t i = 0; i < values.size(); ++i) {
        const float c = coverage(px[i]);
        opaque &= c >= 1.f;
        weighted[i] = fixed(c * values[i]);
    }
    tent(weighted, spare, w, h, box);
    std::vector<float> out(values.size());
    if (opaque) {
        // Tout est couvert : la tente des poids vaut exactement 1 partout, sans la calculer
        for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<float>(static_cast<double>(weighted[i]) / kFixed);
        return out;
    }
    std::vector<int64_t> weights(values.size());
    for (size_t i = 0; i < values.size(); ++i) weights[i] = fixed(coverage(px[i]));
    tent(weights, spare, w, h, box);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = weights[i] > 0 ? static_cast<float>(static_cast<double>(weighted[i]) / static_cast<double>(weights[i])) : values[i];
    return out;
}

// Une classe qu'aucun pixel n'occupe : un pixel non couvert, ou une fenêtre sans pixel couvert
constexpr uint16_t kNoBin = UINT16_MAX;

// La classe d'histogramme d'une luminance
uint16_t bin(float v) { return std::isfinite(v) ? static_cast<uint16_t>(std::round(std::clamp(v, 0.f, 1.f) * static_cast<float>(kBins - 1))) : uint16_t{0}; }

// Histogramme glissant qui connaît sa médiane inférieure
struct Window {
    std::array<uint32_t, kBins> counts{};
    uint32_t total = 0;
    // La classe de la médiane et le nombre de valeurs dans les classes au-dessous
    size_t at = 0;
    uint32_t below = 0;

    void add(uint16_t b)
    {
        if (b == kNoBin) return;
        ++counts[b];
        ++total;
        if (b < at) ++below;
    }
    void remove(uint16_t b)
    {
        if (b == kNoBin) return;
        --counts[b];
        --total;
        if (b < at) --below;
    }
    // La classe de la médiane inférieure, ou kNoBin pour une fenêtre vide
    uint16_t median()
    {
        if (total == 0) return kNoBin;
        const uint32_t k = (total - 1) / 2;
        while (below > k) {
            --at;
            below -= counts[at];
        }
        while (below + counts[at] <= k) {
            below += counts[at];
            ++at;
        }
        return static_cast<uint16_t>(at);
    }
};

// La médiane inférieure des 2r + 1 classes autour de chacune de line (ses bouts répétés)
void runningMedian(const uint16_t* line, int n, int r, uint16_t* out)
{
    const auto at = [&](int i) { return line[std::clamp(i, 0, n - 1)]; };
    Window window;
    for (int i = -r; i <= r; ++i) window.add(at(i));
    for (int x = 0; x < n; ++x) {
        out[x] = window.median();
        window.remove(at(x - r));
        window.add(at(x + r + 1));
    }
}

// La classe typique autour de chaque pixel : la médiane le long de sa ligne sur kWideRadius, puis la médiane de
// celles-ci le long de sa colonne
std::vector<uint16_t> typicalBins(const std::vector<uint16_t>& bins, int w, int h, int radius)
{
    std::vector<uint16_t> rows(bins.size(), kNoBin);
    for (int y = 0; y < h; ++y) runningMedian(bins.data() + static_cast<size_t>(y) * static_cast<size_t>(w), w, radius, rows.data() + static_cast<size_t>(y) * static_cast<size_t>(w));
    std::vector<uint16_t> out(bins.size(), kNoBin), column(static_cast<size_t>(h)), medians(static_cast<size_t>(h));
    for (int x = 0; x < w; ++x) {
        for (int y = 0; y < h; ++y) column[static_cast<size_t>(y)] = rows[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
        runningMedian(column.data(), h, radius, medians.data());
        for (int y = 0; y < h; ++y) out[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = medians[static_cast<size_t>(y)];
    }
    return out;
}

// Lumière linéaire d'une valeur (stored : elle l'est déjà, sinon codée), tenue à 0 ou plus
float linearOf(float v, bool stored)
{
    if (!std::isfinite(v)) return 0.f;
    return stored ? std::max(v, 0.f) : srgbToLinear(std::max(v, 0.f));
}

// Droites entre les points, plates au-delà
float atKnots(const float values[4], float d)
{
    if (d <= kHazeKnots[0]) return values[0];
    for (int i = 1; i < 4; ++i)
        if (d <= kHazeKnots[i]) {
            const float t = (d - kHazeKnots[i - 1]) / (kHazeKnots[i] - kHazeKnots[i - 1]);
            return values[i - 1] + t * (values[i] - values[i - 1]);
        }
    return values[3];
}

// La courbe (e, q) de la Correction du voile a (-1 à 1) pour une couche la plus sombre relative d : les réglages
// mesurés à ±50 et ±100, droites entre eux et depuis 0 (aucun changement : e = q = 1)
std::pair<float, float> curve(float a, float d)
{
    const Curve& half = a > 0 ? kDehaze50 : kHaze50;
    const Curve& full = a > 0 ? kDehaze100 : kHaze100;
    const float m = std::min(std::abs(a), 1.f);
    float lo[2], hi[2], t;
    if (m <= 0.5f) {
        lo[0] = 1.f, lo[1] = 0.f;
        hi[0] = half.exponent, hi[1] = atKnots(half.logScale, d);
        t = m / 0.5f;
    } else {
        lo[0] = half.exponent, lo[1] = atKnots(half.logScale, d);
        hi[0] = full.exponent, hi[1] = atKnots(full.logScale, d);
        t = (m - 0.5f) / 0.5f;
    }
    return {lo[0] + t * (hi[0] - lo[0]), std::exp(lo[1] + t * (hi[1] - lo[1]))};
}

// Correction du voile contre la couleur du voile a (lumière linéaire), force de -1 à 1 (négative : ajoute du voile)
void dehazeAgainst(Px* px, size_t count, const std::array<float, 3>& a, float force, bool hdr, bool stored)
{
    for (size_t i = 0; i < count; ++i) {
        Px& p = px[i];
        if (coverage(p) <= 0.f) continue;
        std::optional<float> rel[3];
        float d = 1.f;
        for (size_t c = 0; c < 3; ++c)
            if (a[c] > 0.f) {
                rel[c] = linearOf(p[c], stored) / a[c];
                d = std::min(d, *rel[c]);
            }
        d = std::clamp(d, 0.f, 1.f);
        const auto [exponent, scale] = curve(force, d);
        for (size_t c = 0; c < 3; ++c) {
            if (!rel[c] || *rel[c] >= 1.f) continue;
            float out = std::fmax(1.f - scale * std::pow(1.f - *rel[c], exponent), 0.f) * a[c];
            if (!stored) out = linearToSrgb(out);
            p[c] = clip(std::isfinite(out) ? out : p[c], hdr);
        }
    }
}

// diff dosé par up là où le pixel est plus clair que son voisinage, par down là où il est plus sombre
float gain(float diff, float up, float down) { return diff * (diff > 0.f ? up : down); }

// Ce que la Clarté +100 ajoute à l'échelle fine pour un pixel plus clair de diff (négatif : plus sombre) que son voisinage
float detail(float diff)
{
    return diff > 0.f ? kDetailGainUp * diff : -kDetailDownScale * std::pow(-diff * 255.f, kDetailDownPower) / 255.f;
}

// Clarté, force de -1 à 1
void localContrast(Px* px, int w, int h, float force, bool hdr, int reduced)
{
    const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> lumas(count);
    for (size_t i = 0; i < count; ++i) lumas[i] = std::clamp(luma(px[i]), -static_cast<float>(kFixedLimit), static_cast<float>(kFixedLimit));
    const auto around = [&](auto box) { return reduced ? weightedMean(px, lumas, w, h, Varying{reducedBox(box.radius, reduced)}) : weightedMean(px, lumas, w, h, box); };
    const std::vector<float> near = around(Fixed<kDetailRadius>());
    const std::vector<float> mid = force < 0.f ? around(Fixed<kMidRadius>()) : std::vector<float>{};
    std::vector<uint16_t> bins(count);
    for (size_t i = 0; i < count; ++i) bins[i] = coverage(px[i]) > 0.f ? bin(lumas[i]) : kNoBin;
    const std::vector<uint16_t> typical = typicalBins(bins, w, h, reducedWide(reduced));
    for (size_t i = 0; i < count; ++i) {
        Px& p = px[i];
        if (coverage(p) <= 0.f) continue;
        const float l = lumas[i];
        // Un pixel au niveau typique alentour (à la classe près) n'est pas déplacé par l'échelle large
        float wide = typical[i] == kNoBin || typical[i] == bins[i] ? 0.f : l - static_cast<float>(typical[i]) / static_cast<float>(kBins - 1);
        wide = gain(wide, kWideGainUp, kWideGainDown);
        const float fine = l - near[i];
        float delta = force > 0.f ? force * (detail(fine) + wide)
                                  : force * (gain(fine, kSoftDetailUp, kSoftDetailDown) + gain(l - mid[i], kSoftMidUp, kSoftMidDown) + wide);
        // Un pixel que la Clarté laisse en place est tenu lui aussi dans la plage du résultat (une valeur 32 bits
        // sous 0 remonte à 0), comme tous ceux qu'elle change
        if (!std::isfinite(delta)) delta = 0.f;
        for (size_t c = 0; c < 3; ++c) p[c] = clip(p[c] + delta, hdr);
    }
}

} // namespace

int clarityReach(float clarity, int reduced)
{
    if (amount(clarity) == 0.f) return 0;
    if (reduced) return std::max({2 * reducedBox(kDetailRadius, reduced), 2 * reducedBox(kMidRadius, reduced), reducedWide(reduced)});
    return std::max({2 * kDetailRadius, 2 * kMidRadius, kWideRadius});
}

bool dehazeReadsImage(float dehaze) { return amount(dehaze) != 0.f; }

std::array<float, 3> hazeColor(const std::array<float, 4>* px, size_t count, bool linear)
{
    std::array<float, 3> haze{};
    for (size_t i = 0; i < count; ++i) {
        if (coverage(px[i]) <= 0.f) continue;
        for (size_t c = 0; c < 3; ++c) haze[c] = std::max(haze[c], linearOf(px[i][c], linear));
    }
    return haze;
}

void clarityDehaze(std::array<float, 4>* px, int w, int h, float clarity, float dehaze, bool hdr, bool linear, const std::array<float, 3>* haze, int reduced)
{
    const float c = amount(clarity), d = amount(dehaze);
    if ((c == 0.f && d == 0.f) || w <= 0 || h <= 0) return;
    const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
    if (d != 0.f) dehazeAgainst(px, count, haze ? *haze : hazeColor(px, count, linear), d, hdr, linear);
    if (c != 0.f) localContrast(px, w, h, c, hdr, reduced);
}

} // namespace img

#include "proof.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

float srgbToLinear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
float linearToSrgb(float v)
{
    v = std::clamp(v, 0.0f, 1.0f);
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f;
}

// Viénot et al. (1999) : RVB linéaire → LMS, et retour (valeurs de l'article)
constexpr float kRgbLms[3][3] = {{17.8824f, 43.5161f, 4.11935f}, {3.45565f, 27.1554f, 3.86714f}, {0.0299566f, 0.184309f, 1.46709f}};
constexpr float kLmsRgb[3][3] = {{0.08094445f, -0.13050441f, 0.11672107f}, {-0.010248533f, 0.054019327f, -0.11361471f}, {-0.000365297f, -0.0041216147f, 0.6935114f}};

std::array<float, 3> mul(const float m[3][3], const std::array<float, 3>& v)
{
    return {m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2], m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2], m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]};
}

uint8_t byte(float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255)); }

} // namespace

std::array<uint8_t, 3> proofColor(ProofKind kind, uint8_t r8, uint8_t g8, uint8_t b8)
{
    const float r = r8 / 255.0f, g = g8 / 255.0f, b = b8 / 255.0f;
    switch (kind) {
    case ProofKind::CyanPlate:
    case ProofKind::MagentaPlate:
    case ProofKind::YellowPlate:
    case ProofKind::BlackPlate:
    case ProofKind::CmyPlate: {
        // Séparation simple : K = 1 − max, puis chaque encre sur ce qui reste
        const float k = 1 - std::max({r, g, b});
        const float c = k >= 1 ? 0 : (1 - r - k) / (1 - k), m = k >= 1 ? 0 : (1 - g - k) / (1 - k), y = k >= 1 ? 0 : (1 - b - k) / (1 - k);
        if (kind == ProofKind::CmyPlate) return {byte(1 - c), byte(1 - m), byte(1 - y)};
        // La plaque seule, imprimée en encre noire sur le papier blanc
        const float ink = kind == ProofKind::CyanPlate ? c : kind == ProofKind::MagentaPlate ? m : kind == ProofKind::YellowPlate ? y : k;
        const uint8_t v = byte(1 - ink);
        return {v, v, v};
    }
    case ProofKind::LegacyMacRgb: {
        // Les nombres gardés, montrés avec un gamma de 1,8 au lieu de la courbe sRGB
        const auto shown = [](float v) { return byte(linearToSrgb(std::pow(std::max(v, 0.0f), 1.8f))); };
        return {shown(r), shown(g), shown(b)};
    }
    case ProofKind::Protanopia:
    case ProofKind::Deuteranopia: {
        // Gamut réduit pour que les couleurs simulées restent affichables
        std::array<float, 3> v{srgbToLinear(r), srgbToLinear(g), srgbToLinear(b)};
        for (float& c : v) c = 0.992052f * c + 0.003974f;
        const auto lms = mul(kRgbLms, v);
        const std::array<float, 3> sim = kind == ProofKind::Protanopia ? std::array<float, 3>{2.02344f * lms[1] - 2.52581f * lms[2], lms[1], lms[2]}
                                                                       : std::array<float, 3>{lms[0], 0.494207f * lms[0] + 1.24827f * lms[2], lms[2]};
        const auto out = mul(kLmsRgb, sim);
        return {byte(linearToSrgb(out[0])), byte(linearToSrgb(out[1])), byte(linearToSrgb(out[2]))};
    }
    default: // CMJN de travail par la séparation simple, sRGB et moniteur sRGB : les couleurs telles quelles
        return {r8, g8, b8};
    }
}

void proofPixels(ProofKind kind, uint8_t* rgba, int w, int h, std::ptrdiff_t stride)
{
    if (kind == ProofKind::WorkingCmyk || kind == ProofKind::InternetSrgb || kind == ProofKind::MonitorRgb) return;
    // Table par couleur droite déjà vue : les images ont peu de couleurs distinctes par tuile
    for (int y = 0; y < h; ++y) {
        uint8_t* p = rgba + y * stride;
        uint32_t lastKey = 0xffffffff;
        std::array<uint8_t, 3> last{};
        for (int x = 0; x < w; ++x, p += 4) {
            const unsigned a = p[3];
            if (!a) continue;
            const uint8_t r = static_cast<uint8_t>(std::min(255u, (p[0] * 255u + a / 2) / a)), g = static_cast<uint8_t>(std::min(255u, (p[1] * 255u + a / 2) / a)),
                          b = static_cast<uint8_t>(std::min(255u, (p[2] * 255u + a / 2) / a));
            const uint32_t key = (uint32_t(r) << 16) | (uint32_t(g) << 8) | b;
            if (key != lastKey) {
                last = proofColor(kind, r, g, b);
                lastKey = key;
            }
            for (int c = 0; c < 3; ++c) p[c] = static_cast<uint8_t>((last[static_cast<size_t>(c)] * a + 127) / 255);
        }
    }
}

} // namespace img

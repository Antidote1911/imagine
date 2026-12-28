#include "proof.h"

#include "color.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {
// Viénot et al. (1999) : RVB linéaire → LMS, et retour (valeurs de l'article)
constexpr float kRgbLms[3][3] = {{17.8824f, 43.5161f, 4.11935f}, {3.45565f, 27.1554f, 3.86714f}, {0.0299566f, 0.184309f, 1.46709f}};
constexpr float kLmsRgb[3][3] = {{0.08094445f, -0.13050441f, 0.11672107f}, {-0.010248533f, 0.054019327f, -0.11361471f}, {-0.000365297f, -0.0041216147f, 0.6935114f}};

std::array<float, 3> mul(const float m[3][3], const std::array<float, 3>& v)
{
    return {m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2], m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2], m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]};
}
float encode(float v) { return linearToSrgb(std::clamp(v, 0.f, 1.f)); }
} // namespace

std::array<float, 3> legacyMac(const std::array<float, 3>& c)
{
    std::array<float, 3> o;
    for (size_t i = 0; i < 3; ++i) o[i] = encode(std::pow(std::max(c[i], 0.f), 1.8f));
    return o;
}

std::array<float, 3> appleRgb(const std::array<float, 3>& c)
{
    static constexpr float m[3][3] = {{1.068716f, -0.078610f, 0.009894f},
                                   {0.024106f, 0.960071f, 0.015823f},
                                   {0.001734f, 0.029741f, 0.968525f}};
    std::array<float, 3> light, o;
    for (size_t i = 0; i < 3; ++i) light[i] = std::pow(std::max(c[i], 0.f), 1.8f);
    for (size_t i = 0; i < 3; ++i) o[i] = encode(std::clamp(m[i][0] * light[0] + m[i][1] * light[1] + m[i][2] * light[2], 0.f, 1.f));
    return o;
}

std::array<float, 3> dichromat(const std::array<float, 3>& c, bool protanopia)
{
    // Gamut réduit pour que les couleurs simulées restent affichables
    std::array<float, 3> v;
    for (size_t i = 0; i < 3; ++i) v[i] = 0.992052f * srgbToLinear(c[i]) + 0.003974f;
    const auto lms = mul(kRgbLms, v);
    const std::array<float, 3> sim = protanopia ? std::array<float, 3>{2.02344f * lms[1] - 2.52581f * lms[2], lms[1], lms[2]}
                                                : std::array<float, 3>{lms[0], 0.494207f * lms[0] + 1.24827f * lms[2], lms[2]};
    auto out = mul(kLmsRgb, sim);
    for (float& x : out) x = encode(x);
    return out;
}

} // namespace img

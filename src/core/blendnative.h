// Fusion en virgule flottante, sur des couleurs droites (non prémultipliées) : documents 16 et 32 bits, CMJN, Lab et
// gris, et effets de calque de ces documents (formules de PhotoCraft, crates/compose/src/psblend.rs et
// crates/color/src/blend.rs).
#pragma once

#include <vector>

#include "blend.h"
#include "color.h"

#include <array>

namespace img {

using PxF = std::array<float, 4>; // R, V, B droits et alpha

// Règles propres au format du document
struct BlendSpace {
    bool lab = false;   // Normal mélange en L*a*b*
    bool hdr = false;   // 32 bits : Additionner et Diviser ne sont pas bornés à 1, ni les modes de teinte
    bool bytes = false; // RVB 8 bits : Couleur plus foncée et plus claire comparent des niveaux entiers
    float gamma = 1;    // calque de texte : gamma du mélange (textEncode), qui passe avant celui en L*a*b*
    static BlendSpace of(PixelFormat f)
    {
        return {f.mode == ColorMode::Lab, f.sample == SampleType::F32 && !f.coverage, f.sample == SampleType::U8 && f.mode == ColorMode::Rgb};
    }
};

// Couleur mélangée B(cb, cs) ; avec une opacité de fond, les huit modes spéciaux tirent la source vers leur neutre
std::array<float, 3> blendExact(BlendMode m, const std::array<float, 3>& cb, const std::array<float, 3>& cs, const BlendSpace& s);
std::array<float, 3> blendExactFill(BlendMode m, const std::array<float, 3>& cb, const std::array<float, 3>& cs, float fill, const BlendSpace& s);
// La source sur le dessous (Fondu se décide avant : dissolveNoise)
PxF compositeExact(BlendMode m, const PxF& b, const PxF& s, float opacity, const BlendSpace& sp);
PxF compositeExactFill(BlendMode m, const PxF& b, const PxF& s, float opacity, float fill, const BlendSpace& sp);
// Une ligne de pixels, Fondu compris, (x, y) étant la position du premier dans le document
void compositeRow(PxF* dst, const PxF* src, int n, BlendMode m, float opacity, float fill, const BlendSpace& sp, int x, int y);
// Mélange prémultiplié de a vers b
PxF mixExact(const PxF& a, const PxF& b, float k);
// Le même dans l'espace où se fond un texte (PhotoCraft mix_premul_gamma)
PxF mixExactGamma(const PxF& a, const PxF& b, float k, float gamma);
// SetLum du W3C (mode Luminosité), bornée à top
std::array<float, 3> setLuminosity(const std::array<float, 3>& c, float l, float top = 1.f);

// Modes de fusion que PhotoCraft grise pour un document de ce format : Remplir, Contour et Atténuer ; Nouveau calque et
// Dégradé ; Nouveau groupe
std::vector<BlendMode> greyedModes(PixelFormat f);
std::vector<BlendMode> greyedLayerModes(PixelFormat f);
std::vector<BlendMode> greyedGroupModes(PixelFormat f);

} // namespace img

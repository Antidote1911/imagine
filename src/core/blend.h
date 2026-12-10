// Modes de fusion des calques (formules séparables de la spécification W3C Compositing).
#pragma once

#include "types.h"

namespace img {

enum class BlendMode : uint8_t {
    Normal,
    Multiply,
    Screen,
    Overlay,
    Darken,
    Lighten,
    ColorDodge,
    ColorBurn,
    HardLight,
    SoftLight,
    Difference,
    Exclusion,
    Add,
    PassThrough, // « Passe-transmission » : groupes seulement (le groupe ne s'isole pas)
    Count
};

// Fusionne n pixels source (prémultipliés) sur dst (prémultiplié), avec l'opacité du calque source.
void blendRow(uint8_t* dst, const uint8_t* src, int n, uint8_t opacity, BlendMode mode);

} // namespace img

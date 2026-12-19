#pragma once

#include "blend.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace img {

std::string paintNetBlendName(BlendMode mode);

// PhotoCraft (color/blend.rs). Même dans un document en virgule flottante, le ou exclusif agit sur huit bits.
template <class T> T paintNetChannel(BlendMode mode, T back, T src)
{
    const auto reflect = [](T b, T s) { return s >= T(1) ? T(1) : std::min(T(1), b * b / (T(1) - s)); };
    const auto byte = [](T v) { return !(v > 0) ? 0 : v >= 1 ? 255 : static_cast<int>(std::round(v * T(255))); };
    switch (mode) {
    case BlendMode::Reflect: return reflect(back, src);
    case BlendMode::Glow: return reflect(src, back);
    case BlendMode::Negation: return T(1) - std::abs(T(1) - back - src);
    case BlendMode::Xor: return T(byte(back) ^ byte(src)) / T(255);
    // Aux extrémités, Paint.NET donne la priorité à la source, Photoshop au fond.
    case BlendMode::PaintNetColorBurn: return src <= T(0) ? T(0) : std::max(T(0), T(1) - (T(1) - back) / src);
    case BlendMode::PaintNetColorDodge: return src >= T(1) ? T(1) : std::min(T(1), back / (T(1) - src));
    default: return src;
    }
}

} // namespace img

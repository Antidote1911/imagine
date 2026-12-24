// Calque de filtre : le filtre lit le composite des calques précédents de la même pile.
#pragma once

#include "types.h"

#include <array>
#include <vector>

namespace img {

enum class SharpenBlur : uint8_t { Gaussian, Lens, Motion };

struct SharpenTone {
    int fade = 0, width = 50, radius = 1; // %, %, px
    bool operator==(const SharpenTone&) const = default;
    bool valid() const { return fade >= 0 && fade <= 100 && width >= 0 && width <= 100 && radius >= 1 && radius <= 100; }
};
using SharpenTones = std::array<SharpenTone, 2>; // tons foncés, tons clairs

struct FilterLayer {
    // Identifiants persistants du bloc LFTR, dans l'ordre des familles du menu.
    enum class Kind : uint8_t {
        Blur, BlurMore, GaussianBlur, BoxBlur, MotionBlur, SurfaceBlur,
        Sharpen, SharpenMore, SharpenEdges, UnsharpMask, SmartSharpen,
        AddNoise, Despeckle, Median, DustAndScratches, Mosaic,
        Emboss, FindEdges, Solarize, HighPass, Minimum, Maximum
    };
    Kind kind = Kind::Blur;
    std::array<float, 3> params{}; // champs du dialogue dans l'ordre, dont les options (0 ou 1)
    uint32_t seed = 0;            // un bruit stable, même après réouverture

    SharpenTones tones{}; // Netteté optimisée
    SharpenBlur remove = SharpenBlur::Gaussian;
    int angle = 0;

    bool operator==(const FilterLayer&) const = default;
    bool configurable() const;
    bool valid() const;
    int reach() const;
    // Le même effet sur une image réduite de scale (0,5 : deux fois plus petite), pour un aperçu
    FilterLayer reduced(double scale) const;
    void apply(std::vector<float>& rgba, Rect area) const;
};

} // namespace img

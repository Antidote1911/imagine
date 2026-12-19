// Contour du Crayon et de la gomme en mode Crayon, mesuré dans PhotoCraft
// (crates/paint/src/render/pencil_rim.rs, #17698 et #17699). Mesures en RVB uniquement.
#pragma once

#include "nativepixels.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace img {

struct PencilRim {
    int diameter;
    float minHardness;
    int limit;
    // Coordonnées du premier octant, doublées pour les diamètres pairs. Ces points inversent le test du disque.
    std::initializer_list<std::pair<int, int>> exceptions;

    bool covers(float x, float y) const
    {
        const int a = static_cast<int>(2 * std::abs(x)), b = static_cast<int>(2 * std::abs(y));
        const bool inside = a * a + b * b <= limit;
        if (exceptions.size() == 0 || std::max(a, b) < exceptions.begin()->first) return inside;
        const std::pair offset{std::max(a, b), std::min(a, b)};
        return inside != std::binary_search(exceptions.begin(), exceptions.end(), offset);
    }
};

// Pour les diamètres et les formats absents des mesures, on garde le disque géométrique.
inline const PencilRim* pencilRim(const DocumentColor* color, float diameter, float hardness)
{
    if (diameter < 16 || diameter > 501 || !std::isfinite(diameter)) return nullptr;
    if (color && (color->format.mode != ColorMode::Rgb || color->format.sample == SampleType::F32)) return nullptr;
    static constexpr PencilRim rgb8[] = {
        {17, 82.5f, 288, {}},
        {17, 0.0f, 272, {}},
        {30, 62.5f, 898, {}},
        {30, 0.0f, 890, {}},
        {35, 62.5f, 1224, {}},
        {35, 37.5f, 1220, {}},
        {35, 13.0f, 1220, {{34, 8}}},
        {35, 0.0f, 1192, {}},
        {40, 37.5f, 1594, {}},
        {40, 0.0f, 1586, {}},
        {45, 62.5f, 2020, {}},
        {45, 37.5f, 2020, {{42, 16}}},
        {45, 0.0f, 2000, {}},
        {50, 82.5f, 2498, {}},
        {50, 13.0f, 2482, {}},
        {50, 0.0f, 2482, {{49, 9}}},
        {75, 82.5f, 5620, {}},
        {75, 62.5f, 5620, {{74, 12}}},
        {75, 37.5f, 5608, {}},
        {75, 13.0f, 5584, {}},
        {75, 0.0f, 5576, {}},
        {100, 75.0f, 10018, {}},
        {100, 25.0f, 9962, {}},
        {100, 0.0f, 9922, {}},
        {150, 75.0f, 22522, {}},
        {150, 25.0f, 22442, {{133, 69}, {149, 15}}},
        {150, 0.0f, 22354, {{139, 55}, {147, 27}}},
        {200, 75.0f, 39994, {{153, 129}, {175, 97}, {187, 71}}},
        {200, 25.0f, 39850, {{149, 133}, {159, 121}}},
        {200, 0.0f, 39730, {{143, 139}, {145, 137}, {191, 57}, {199, 11}}},
        {300, 75.0f, 90082, {{221, 203}, {223, 201}, {235, 187}, {279, 111}, {297, 43}, {299, 25}}},
        {300, 25.0f, 89690, {{215, 209}, {231, 191}, {239, 181}, {253, 161}, {275, 119}, {289, 79}, {299, 17}}},
        {300, 0.0f, 89330, {{227, 195}, {235, 185}}},
        {500, 75.0f, 250282, {{357, 351}, {359, 349}, {377, 329}, {379, 327}, {391, 313}, {445, 229}, {447, 225}, {465, 185},
                             {467, 179}, {471, 169}, {485, 123}, {493, 85}, {497, 57}, {499, 35}}},
        {500, 25.0f, 249202, {{357, 349}, {359, 347}, {361, 345}, {363, 343}, {369, 337}, {379, 325}, {389, 313}, {417, 275},
                             {447, 223}, {449, 219}, {457, 201}, {459, 197}, {489, 101}, {499, 7}, {499, 9}, {499, 11}, {499, 13}}},
        {500, 0.0f, 248202, {{369, 335}, {371, 333}, {385, 317}, {393, 307}, {399, 299}, {405, 291}, {413, 279}, {417, 273},
                             {437, 239}, {461, 189}, {465, 179}, {473, 157}, {487, 105}}},
    };
    static constexpr PencilRim rgb16[] = {
        {75, 0.0f, 5636, {}},
        {100, 0.0f, 10018, {}},
    };
    const auto find = [diameter, hardness](const auto& data) -> const PencilRim* {
        const int size = static_cast<int>(std::lround(diameter));
        if (std::abs(static_cast<float>(size) - diameter) >= 1e-3f) return nullptr;
        for (const auto& band : data) {
            if (band.diameter > size) break;
            if (band.diameter == size && hardness * 100 >= band.minHardness) return &band;
        }
        return nullptr;
    };
    return color && color->format.sample == SampleType::U16 ? find(rgb16) : find(rgb8);
}

} // namespace img

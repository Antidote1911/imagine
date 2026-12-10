#pragma once

#include "blend.h"
#include "tilebuffer.h"

#include <string>

namespace img {

// Calque de pixels, de la taille du document. La copie est légère (tuiles partagées).
struct Layer {
    std::string name; // UTF-8
    bool visible = true;
    uint8_t opacity = 255;
    BlendMode blend = BlendMode::Normal;
    TileBuffer pixels;
};

} // namespace img

// Pinceau rond et gomme.
//
// Un trait accumule une couverture (16 bits) par pixel, puis recalcule chaque pixel touché à partir du
// calque tel qu'il était au début du trait : l'opacité plafonne ainsi sur tout le trait, et seul le flux
// s'accumule d'un tampon à l'autre, comme dans Photoshop.
#pragma once

#include "layer.h"

#include <array>
#include <memory>
#include <vector>

namespace img {

struct BrushSettings {
    float size = 24;        // diamètre en pixels
    float hardness = 0.8f;  // 0 (flou) à 1 (net)
    float opacity = 1;      // plafond du trait
    float flow = 1;         // dépôt par tampon
    float spacing = 0.1f;   // distance entre tampons, en fraction du diamètre
    bool pressureSize = true;
    bool pressureFlow = false;
};

class BrushStroke {
public:
    // color : alpha droit (non prémultiplié). erase : le trait efface au lieu de peindre.
    // Le calque doit rester en place pendant toute la durée du trait.
    BrushStroke(Layer& layer, const BrushSettings& settings, Rgba8 color, bool erase);

    // Les deux renvoient le rectangle modifié. pressure dans [0, 1].
    Rect begin(float x, float y, float pressure);
    Rect lineTo(float x, float y, float pressure);

private:
    using Coverage = std::array<uint16_t, kTile * kTile>;

    Rect dab(float x, float y, float pressure);
    float stepFor(float pressure) const;
    float radiusFor(float pressure) const;

    Layer& layer_;
    TileBuffer base_; // calque au début du trait
    BrushSettings s_;
    Rgba8 color_;
    bool erase_;
    std::vector<std::unique_ptr<Coverage>> cov_;
    float x_ = 0, y_ = 0, p_ = 1;
    float next_ = 0; // distance restante avant le prochain tampon
};

} // namespace img

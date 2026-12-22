// Pointes calculées des formes intégrées : bruit à graine et géométrie simple, sans fichier de formes
// (dessins de PhotoCraft, crates/paint/src/procedural.rs). n : côté en pixels.
#pragma once

#include "brushtip.h"

#include <cstdint>
#include <memory>

namespace img::tips {

using Tip = std::shared_ptr<const BrushTip>;

Tip chalk(int n, uint32_t seed);              // disque au bord déchiré, intérieur granuleux
Tip spatter(int n, uint32_t seed, int drops); // gouttes de tailles diverses
// Tache mouillée : disque au contour irrégulier, plus clair sur une bande au bord (fraction du rayon). Avec Bords
// humides, le pigment sèche en un trait fin le long du contour.
Tip wetBlot(int n, uint32_t seed, float band);
Tip raggedDisc(int n, uint32_t seed); // disque plein au contour déchiré, pour une Forme double
Tip salt(int n, uint32_t seed, int grains);
Tip bristle(int n, uint32_t seed); // poils parallèles dans une ellipse
Tip charcoal(int n, uint32_t seed);
Tip leaf(int n);
Tip grass(int n, uint32_t seed, int blades);
Tip sponge(int n, uint32_t seed);
Tip star(int n);
Tip rake(int n, uint32_t seed, int bristles);

} // namespace img::tips

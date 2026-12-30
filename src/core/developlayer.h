#pragma once

#include "cameraraw.h"

#include <array>

// Calque de réglage Développement RAW (PhotoCraft #1755, compose/src/adjust/raw_develop.rs) : les réglages du filtre de
// développement RAW, calculés sur ce qui est sous le calque

namespace img {

// Vrai si un réglage mesure toute l'image, lit autour des pixels ou suit le cadre. Les autres se calculent par tuiles, grain
// compris : il se cherche aux coordonnées du document
bool developNeedsFrame(const CameraRaw& p);

// Les réglages ramenés dans les bornes de la boîte, sans la courbe d'un document : le calque prend celle du sien
CameraRaw boundedDevelop(CameraRaw p);

struct DevelopPart {
    int x = 0, y = 0, w = 0, h = 0; // la partie du document que tient le tampon
    Rect shown{};                   // ce qui servira, dans le tampon ; vide : tout
    uint32_t seed = 0;              // du grain
    float gamma = 0;                // la courbe du document (cameraRawGamma)
    int reduced = 0;                // image réduite de moitié autant de fois
    bool hdr = false, gray = false; // 32 bits, sans bornes ; document en gris, où chaque pixel développé redevient gris
};

// px : RVBA non prémultiplié, w × h. L'opacité et les pixels entièrement transparents restent tels quels
void developLayer(std::array<float, 4>* px, const CameraRaw& p, const DevelopPart& part);

} // namespace img

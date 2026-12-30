// Ombres, Hautes lumières, Clarté, Texture et Correction du voile d'une photo RAW à son ouverture : ils agissent en lumière
// linéaire, comme Camera Raw, et non sur l'image développée comme le filtre (PhotoCraft #3815, crates/raw/src/tone.rs).
#pragma once
#include "cameraraw.h"

namespace img
{
// Des réglages, ceux que rawTone applique ; et les réglages qui restent au développement
bool hasRawTone(const CameraRaw& p);
CameraRaw withoutRawTone(CameraRaw p);
// px : RVBA droit en ProPhoto, de gamma 1,8, de 0 à 1 ; l'alpha n'est ni lu ni touché
void rawTone(std::vector<float>& px, int w, int h, const CameraRaw& p);
} // namespace img

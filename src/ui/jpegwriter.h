#pragma once

#include "imageio.h"

namespace imageio {

// JPEG gris, RVB ou CMJN 8 bits, après traitement de la transparence par forFile.
// Comme pour le codeur de Qt, le profil est inséré à part par jpegWithIcc. Le fichier part au fur et à mesure dans le puits.
bool encodeJpeg(const img::FlatBands& image, const img::FileSink& sink, const WriteOptions& options);

} // namespace imageio

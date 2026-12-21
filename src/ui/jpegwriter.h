#pragma once

#include "imageio.h"

namespace imageio {

// JPEG gris, RVB ou CMJN 8 bits, après traitement de la transparence par forFile.
// Comme pour le codeur de Qt, le profil est inséré ensuite par jpegWithIcc.
QByteArray encodeJpeg(const img::FlatImage& image, const WriteOptions& options);

} // namespace imageio

#pragma once

#include <QByteArrayView>

namespace imageio {

// Identifiant privé pour garder le même décodage EXIF et animé si Qt fournit aussi son module webp.
inline constexpr char kWebpFormat[] = "imagine-webp";
// Texte de l'image à écrire : sa résolution, en pixels par pouce
inline constexpr char kDensityKey[] = "imagine-resolution";

inline bool isWebp(QByteArrayView bytes)
{
    return bytes.size() >= 12 && bytes.startsWith("RIFF") && bytes.sliced(8, 4) == "WEBP";
}

} // namespace imageio

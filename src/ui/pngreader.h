// Grands PNG courants (gris ou RVB, avec ou sans transparence, 8 ou 16 bits, non entrelacés), lus directement dans les tuiles.
#pragma once

#include "core/document.h"

#include <QByteArray>

namespace imageio {
enum class PngRead { UseQt, Read, TooLarge };
// Les mêmes pixels que par Qt ; tout ce qui sort de l'ordinaire (bloc particulier, somme de contrôle fausse, données coupées)
// lui revient. budget : octets disponibles pour les tuiles et la bande de travail
PngRead readPngBands(const QByteArray& data, img::Document& doc, const std::string& background, const std::string& layer, const QByteArray& icc, double dpi,
                     uint64_t budget);
} // namespace imageio

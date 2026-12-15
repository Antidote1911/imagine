// Histogramme du panneau Histogramme (règles de PhotoCraft) : RVB (moyenne des trois couches), rouge, vert,
// bleu et luminosité (0,30 R + 0,59 V + 0,11 B), sur les pixels visibles ; statistiques de Photoshop. Un document CMJN
// compte ses encres (niveau 255 : pas d'encre) et leur moyenne, un document Lab sa clarté, a et b, un gris ses gris.
#pragma once

#include "nativepixels.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace img {

// Rgb : le composite (moyenne des encres, clarté, gris) ; Red, Green, Blue : aussi cyan, magenta, jaune, ou a et b
enum class HistChannel { Rgb, Red, Green, Blue, Luminosity, Black };

struct Histogram {
    std::array<std::array<uint32_t, 256>, 6> bins{}; // dans l'ordre de HistChannel
    uint64_t pixels = 0;                             // pixels comptés, transparents compris (« Pixels »)
    const std::array<uint32_t, 256>& channel(HistChannel c) const { return bins[static_cast<size_t>(c)]; }
};

// Ajoute n pixels RVBA prémultipliés ; cover (facultatif) : couverture de la sélection, 0 = hors sélection
void addToHistogram(Histogram& h, const uint8_t* rgba, int n, const uint8_t* cover = nullptr);
// De même pour n pixels normalisés dans le format du document (readNative, mergedNative)
void addToHistogram(Histogram& h, const DocumentColor& c, const float* px, int n, const uint8_t* cover = nullptr);

struct HistogramStats {
    double mean = 0, stdDev = 0;
    int median = 0;
    uint64_t count = 0;    // pixels aux niveaux [lo, hi]
    double percentile = 0; // part des pixels aux niveaux ≤ hi, en %
};
// Statistiques de Photoshop : moyenne, écart type et médiane de toute la couche ; nombre et pourcentage pour la
// plage de niveaux [lo, hi] (un seul niveau : lo = hi)
HistogramStats histogramStats(const std::array<uint32_t, 256>& bins, int lo, int hi);

} // namespace img
